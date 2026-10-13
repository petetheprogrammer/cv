"""Exercise the real native reuse downloader against disposable HTTP fixtures.

Optional --base/--target performs a read-only, full-size release reconstruction.
Never executes a package, touches a customer install, or contacts the live feed.
"""
import argparse
import hashlib
import http.server
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import threading
import time
import unittest
import zipfile


class RangeServer(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, path, mode="normal"):
        super().__init__(("127.0.0.1", 0), Handler)
        self.path, self.mode, self.requests, self.sent = path, mode, [], 0

    def __enter__(self):
        self.thread = threading.Thread(target=self.serve_forever, daemon=True)
        self.thread.start()
        return self

    def __exit__(self, *_):
        self.shutdown()
        self.server_close()
        self.thread.join()


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        server = self.server
        size = server.path.stat().st_size
        raw = self.headers.get("Range", "")
        server.requests.append(raw)
        try:
            start, end = map(int, raw.removeprefix("bytes=").split("-"))
            if server.mode == "slow":
                time.sleep(0.5)
            if server.mode == "redirect":
                self.send_response(302)
                self.send_header("Location", "/never-follow")
                self.end_headers()
                return
            if server.mode == "ignore":
                start, end = 0, size - 1
                self.send_response(200)
            else:
                self.send_response(206)
                self.send_header("Content-Range", f"bytes {start}-{end}/{size + (server.mode == 'wrong')}")
            self.send_header("Content-Length", str(end - start + 1))
            if server.mode == "encoding":
                self.send_header("Content-Encoding", "gzip")
            self.end_headers()
            left = end - start + 1
            if server.mode == "truncate":
                left //= 2
            with server.path.open("rb") as file:
                file.seek(start)
                while left:
                    chunk = file.read(min(left, 65536))
                    if not chunk:
                        break
                    self.wfile.write(chunk)
                    server.sent += len(chunk)
                    left -= len(chunk)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def run(fixture, base, target, output, mode="normal", **options):
    with RangeServer(target, mode) as server:
        config = dict(url=f"http://127.0.0.1:{server.server_port}/package.nupkg", size=target.stat().st_size,
                      sha256=digest(target), bases=[str(base)], output=str(output), loopbackTest=True)
        config.update(options)
        path = output.with_suffix(".request.json")
        path.write_text(json.dumps(config), encoding="utf-8")
        completed = subprocess.run([str(fixture), str(path)], capture_output=True, text=True, timeout=180)
        if completed.returncode:
            raise AssertionError(completed.stdout + completed.stderr)
        result = json.loads(completed.stdout)
        result["requests"] = len(server.requests)
        result["served"] = server.sent
        return result


def archive(path, runtime, executable=b"application", changed=b"small changed file"):
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as package:
        for name, data in [("lib/app/Apollo.exe", executable), ("lib/app/python-runtime/gpu.dll", runtime),
                           ("lib/app/python-runtime/changed.dll", changed), ("package.nuspec", b"metadata")]:
            entry = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            entry.compress_type = zipfile.ZIP_DEFLATED
            package.writestr(entry, data)


class ReuseTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="apollo-reuse-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.base, self.target, self.output = [self.root / x for x in ("base.nupkg", "target.nupkg", "output.nupkg")]
        self.runtime = os.urandom(1024 * 1024)
        archive(self.base, self.runtime)
        archive(self.target, self.runtime, b"new executable with different length")

    def attempt(self, **kwargs):
        return run(FIXTURE, self.base, self.target, self.output, **kwargs)

    def fallback(self, **kwargs):
        result = self.attempt(**kwargs)
        self.assertEqual("fallback", result["status"])
        self.assertFalse(self.output.exists(), "unverified partial package must not be committed")
        return result

    def test_reuses_gpu_records_and_verifies_exact_target(self):
        result = self.attempt()
        self.assertEqual("ready", result["status"])
        self.assertEqual(digest(self.target), digest(self.output))
        self.assertGreater(result["reused"], 1024 * 1024)
        self.assertLess(result["downloaded"], 70000)

    def test_changed_runtime_is_downloaded(self):
        archive(self.base, self.runtime, changed=os.urandom(128 * 1024))
        archive(self.target, self.runtime, changed=os.urandom(128 * 1024))
        result = self.attempt()
        self.assertEqual("ready", result["status"])
        self.assertEqual(digest(self.target), digest(self.output))
        self.assertLess(result["downloaded"], 210000)

    def test_cache_corruption_cannot_replace_signed_bytes(self):
        with zipfile.ZipFile(self.base) as z:
            offset = z.getinfo("lib/app/python-runtime/gpu.dll").header_offset + 200
        with self.base.open("r+b") as f:
            f.seek(offset); original = f.read(1); f.seek(offset); f.write(bytes([original[0] ^ 1]))
        self.fallback()

    def test_wrong_signed_hash_discards_reconstruction(self):
        self.fallback(sha256="0" * 64)

    def test_missing_cache(self):
        self.base.unlink()
        self.fallback()

    def test_all_dependencies_changed(self):
        archive(self.target, os.urandom(1024 * 1024))
        self.fallback()

    def test_unsupported_servers_fall_back(self):
        for mode in ("ignore", "wrong", "redirect", "encoding", "truncate"):
            with self.subTest(mode=mode):
                result = self.fallback(mode=mode)
                self.assertEqual(1, result["requests"])

    def test_production_rejects_cleartext(self):
        self.assertEqual(0, self.fallback(loopbackTest=False)["requests"])

    def test_cancel_during_network_or_copy(self):
        for options in (dict(cancelImmediately=True), dict(mode="slow", cancelAfterMs=40), dict(cancelAfterBytes=500000)):
            with self.subTest(options=options):
                result = self.attempt(**options)
                self.assertEqual("cancelled", result["status"])
                self.assertFalse(self.output.exists())

    def test_unsupported_and_malformed_zip(self):
        original = self.target.read_bytes()
        eocd = original.rfind(b"PK\x05\x06")
        central = struct.unpack_from("<I", original, eocd + 16)[0]
        for position, data in [(eocd + 4, b"\x01\x00"), (eocd + 10, b"\xff\xff"),
                               (eocd + 12, struct.pack("<I", 17 * 1024 * 1024)),
                               (central + 42, b"\xff\xff\xff\x7f"), (central, b"BAD!")]:
            with self.subTest(position=position):
                changed = bytearray(original); changed[position:position + len(data)] = data
                self.target.write_bytes(changed)
                self.fallback()

    def test_duplicate_and_unsafe_entries(self):
        for name in ("../escape", "lib/app/../escape", "lib/app/Apollo.exe", "lib/app/APOLLO.exe"):
            with self.subTest(name=name):
                archive(self.target, self.runtime)
                with zipfile.ZipFile(self.target, "a") as z:
                    z.writestr(name, b"bad")
                self.fallback()

    def test_zip_symlink_and_overlapping_records_are_not_reused(self):
        with zipfile.ZipFile(self.target, "a") as z:
            entry = zipfile.ZipInfo("lib/app/python-runtime/link")
            entry.create_system = 3
            entry.external_attr = 0o120777 << 16
            z.writestr(entry, b"elsewhere")
        self.fallback()
        archive(self.target, self.runtime)
        data = bytearray(self.target.read_bytes())
        central = data.find(b"PK\x01\x02")
        second = data.find(b"PK\x01\x02", central + 4)
        struct.pack_into("<I", data, second + 42, 0)
        self.target.write_bytes(data)
        self.fallback()

    @unittest.skipUnless(os.name == "nt", "Windows cache-path boundary")
    def test_junction_cache_is_rejected(self):
        real = self.root / "real"; real.mkdir()
        self.base.rename(real / "base.nupkg")
        link = self.root / "redirect"
        # All paths are generated by TemporaryDirectory; remove only the junction.
        subprocess.run(["cmd.exe", "/c", "mklink", "/J", str(link), str(real)], check=True, capture_output=True)
        try:
            self.base = link / "base.nupkg"
            self.fallback()
        finally:
            os.rmdir(link)

    def test_installed_cache_discovery(self):
        binary = self.root / "install/current"; binary.mkdir(parents=True)
        packages = binary.parent / "packages"; packages.mkdir()
        self.base.rename(packages / "ApolloProject.Apollo-1.0.0-full.nupkg")
        result = self.attempt(binaryDirectory=str(binary), version="1.0.0", dataDirectory=str(self.root / "profile"))
        self.assertEqual("ready", result["status"])
        self.assertEqual(digest(self.target), digest(self.output))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--fixture", type=Path, required=True)
    parser.add_argument("--base", type=Path)
    parser.add_argument("--target", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    FIXTURE = args.fixture.resolve()
    if args.base and args.target and args.output:
        result = run(FIXTURE, args.base, args.target, args.output)
        assert result["status"] == "ready", result
        assert digest(args.output) == digest(args.target)
        result.update(size=args.target.stat().st_size, sha256=digest(args.output))
        args.output.with_suffix(".result.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
        print(json.dumps(result, indent=2))
    else:
        unittest.main(argv=[__file__], verbosity=2)
