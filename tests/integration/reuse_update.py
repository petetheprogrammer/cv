"""Real Velopack apply/restart with native Controller and process-local TLS trust."""
import argparse
import http.server
import json
import os
from pathlib import Path
import shutil
import ssl
import subprocess
import threading
import time
import zipfile


class Host(http.server.ThreadingHTTPServer):
    daemon_threads = True


class Handler(http.server.BaseHTTPRequestHandler):
    # Keep framed TLS connections alive like Kestrel. Python's HTTP/1.0 socket
    # close omits TLS close_notify and can truncate Schannel's buffered records.
    protocol_version = "HTTP/1.1"
    def log_message(self, *_):
        pass

    def do_GET(self):
        host = self.server
        path = host.manifest if self.path == "/manifest.json" else host.package if self.path == "/" + host.package.name else None
        if not path:
            self.send_error(404)
            return
        size = path.stat().st_size
        start, end = 0, size - 1
        is_range = path == host.package and bool(self.headers.get("Range"))
        if path == host.package:
            host.requests.append("range" if is_range else "full")
        if is_range and host.mode != "ignore":
            start, end = map(int, self.headers["Range"].removeprefix("bytes=").split("-"))
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        else:
            self.send_response(200)
        self.send_header("Content-Length", str(end - start + 1))
        self.end_headers()
        try:
            with path.open("rb") as stream:
                stream.seek(start)
                remaining = end - start + 1
                while remaining:
                    data = stream.read(min(65536, remaining))
                    if not data:
                        break
                    self.wfile.write(data)
                    remaining -= len(data)
        except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError, ssl.SSLEOFError):
            pass


def run(args):
    root = args.root.resolve()
    root.mkdir()  # refuse existing test workspace
    key_path = root / "test-tls.key"
    host = None
    try:
        subprocess.run(["pwsh", "-NoProfile", "-File", str(Path(__file__).with_name("New-ReuseTestCertificate.ps1")), "-Directory", str(root)], check=True)
        host = Host(("127.0.0.1", 0), Handler)
        host.package = args.target.resolve()
        host.manifest = root / "manifest.json"
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(root / "test-ca.pem", key_path)
        host.socket = context.wrap_socket(host.socket, server_side=True)
        origin = f"https://127.0.0.1:{host.server_port}/"
        notes = root / "notes.json"; notes.write_text('["Reusable runtime test"]')
        subprocess.run([str(args.signer), "--key", args.key, "--package", str(host.package), "--version", "1.0.1", "--url", origin + host.package.name,
                        "--sequence", "1", "--notes", str(notes), "--out", str(host.manifest), "--channel", args.channel], check=True)
        thread = threading.Thread(target=host.serve_forever, daemon=True); thread.start()
        results = []
        scenarios = [("reuse", "ready-only"), ("cancel", "cancel"), ("ignore", "ready-only"), ("corrupt-cache", "ready-only"), ("apply", "apply")]
        scenarios += [("ignore", "ready-only")] * (args.fallback_repeats - 1)
        for index, (name, mode) in enumerate(scenarios):
            scenario = root / f"{index}-{name}"; scenario.mkdir()
            with zipfile.ZipFile(args.portable) as portable:
                portable.extractall(scenario / "install")
            # Portable fixtures do not always include the Setup package cache.
            cache = scenario / "install/packages"; cache.mkdir(exist_ok=True)
            base = cache / "ApolloProject.Apollo-1.0.0-full.nupkg"
            shutil.copyfile(args.base, base)
            if name == "corrupt-cache":
                with zipfile.ZipFile(base) as package:
                    offset = package.getinfo("lib/app/python-runtime/inert-test-runtime.bin").header_offset + 200
                with base.open("r+b") as stream:
                    stream.seek(offset); before = stream.read(1); stream.seek(offset); stream.write(bytes([before[0] ^ 1]))
            profile = scenario / "user-data"; profile.mkdir()
            sentinel = profile / "settings.ini"; sentinel.write_bytes(b"keep-user-settings")
            config = dict(manifest=origin + "manifest.json", spki=args.spki, mode=mode, evidence="result.json", channel=args.channel, testCa=str(root / "test-ca.pem"))
            (scenario / "test-config.json").write_text(json.dumps(config))
            host.mode, host.requests = name, []
            completed = subprocess.run([str(scenario / "install/current/Apollo.exe")], env={**os.environ, "QT_QPA_PLATFORM": "offscreen"}, timeout=75,
                                       creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
            report = scenario / "result.json"
            result = json.loads(report.read_text()) if report.exists() else {}
            assert completed.returncode == 0, (name, completed.returncode, result)
            expected = "updated-and-restarted" if mode == "apply" else "download-cancelled" if mode == "cancel" else "verified-ready"
            deadline = time.monotonic() + 45
            while result.get("state") != expected and time.monotonic() < deadline:
                time.sleep(0.1)
                result = json.loads(report.read_text())
            assert result.get("state") == expected, (name, result)
            assert "range" in host.requests, (name, host.requests)
            assert ("full" in host.requests) == (name in ("ignore", "corrupt-cache")), (name, host.requests)
            assert sentinel.read_bytes() == b"keep-user-settings"
            if name == "apply":
                assert result["version"] == "1.0.1"
            results.append(dict(scenario=name, state=result["state"], rangeRequests=host.requests.count("range"), fullRequests=host.requests.count("full")))
        (root / "summary.json").write_text(json.dumps(results, indent=2))
        print(json.dumps(results, indent=2))
    finally:
        if host:
            # shutdown requires serve_forever to have been started.
            if "thread" in locals():
                host.shutdown(); thread.join()
            host.server_close()
        key_path.unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("root", "portable", "base", "target", "signer"):
        parser.add_argument("--" + name, type=Path, required=True)
    for name in ("key", "spki", "channel"):
        parser.add_argument("--" + name, required=True)
    parser.add_argument("--fallback-repeats", type=int, default=1)
    run(parser.parse_args())
