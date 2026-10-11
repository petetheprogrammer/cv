"""Run after the native build: actual beta publication and signature checks offline."""
import base64
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import uuid

import pytest

ROOT = Path(__file__).resolve().parents[2]
pytestmark = pytest.mark.skipif(sys.platform != "win32", reason="Windows release tooling")


@pytest.fixture
def candidate(tmp_path):
    signer = Path(os.environ.get("APOLLO_TEST_UPDATE_SIGNER", ROOT / "build/apollo_sign_update.exe"))
    if not signer.is_file():
        pytest.fail("Build apollo_sign_update or set APOLLO_TEST_UPDATE_SIGNER before this integration suite")
    key = "Apollo.AutomatedTest.BetaPublication." + uuid.uuid4().hex
    def native(*args):
        return subprocess.run([str(signer), *args], capture_output=True, text=True, timeout=30)
    result = native("--key", key, "--public-key")
    assert result.returncode == 0, result.stderr
    try:
        pin = result.stdout.strip()
        package = tmp_path / "ApolloProject.Apollo-1.0.1-beta-full.nupkg"
        setup = tmp_path / "ApolloProject.Apollo-beta-Setup.exe"
        package.write_bytes(b"inert test package - never distributed")
        setup.write_bytes(b"inert test setup - never executed")
        notes = tmp_path / "notes.json"
        notes.write_text('["Fixture release"]', encoding="utf-8")
        manifest = tmp_path / "manifest.json"
        url = "https://updates.example.test/beta/"
        result = native("--key", key, "--channel", "beta", "--package", str(package), "--version", "1.0.1",
                        "--url", url + package.name, "--sequence", "1", "--notes", str(notes), "--out", str(manifest))
        assert result.returncode == 0, result.stderr
        receipt = {"schema": 2, "commit": "a" * 40, "archiveSha256": "b" * 64,
                   "version": "1.0.1", "channel": "beta", "notes": ["Fixture release"],
                   "unsignedBeta": True, "privateTest": False, "windowsSigned": False, "customerReleaseReady": False,
                   "updateConfig": {"version": "1.0.1", "channel": "beta", "manifestUrl": url + "manifest.json",
                                    "publicSpki": pin, "accessTeam": "", "accessAudience": ""},
                   "files": [{"file": p.name, "sha256": hashlib.sha256(p.read_bytes()).hexdigest()} for p in (package, setup)]}
        (tmp_path / "candidate.json").write_text(json.dumps(receipt), encoding="utf-8")
        yield tmp_path, signer, receipt
    finally:
        result = native("--key", key, "--delete-test-key")
        assert result.returncode == 0, "Throwaway signing key cleanup failed"


def publish(candidate):
    folder, signer, receipt = candidate
    (folder / "candidate.json").write_text(json.dumps(receipt), encoding="utf-8")
    return subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "tools/New-UpdatePublication.ps1"),
                           "-UnsignedBeta", "-CandidateDirectory", str(folder), "-VerifierPath", str(signer),
                           "-Manifest", str(folder / "manifest.json"), "-Package", str(folder / "ApolloProject.Apollo-1.0.1-beta-full.nupkg"),
                           "-Installer", str(folder / "ApolloProject.Apollo-beta-Setup.exe"), "-OutputDirectory", str(folder / "publication")],
                          capture_output=True, text=True, timeout=30)


def test_valid_unsigned_beta_still_requires_real_release_signature(candidate):
    result = publish(candidate)
    assert result.returncode == 0, result.stderr
    folder, _, _ = candidate
    index = json.loads((folder / "publication/publication.json").read_text(encoding="utf-8-sig"))
    assert index["schema"] == 2 and index["unsignedBeta"] and not index["privateTest"]
    assert len(index["files"]) == 3
    for entry in index["files"]:
        content = (folder / "publication" / entry["file"]).read_bytes()
        assert len(content) == entry["size"] and hashlib.sha256(content).hexdigest() == entry["sha256"]
    assert not (folder / "publication/candidate.json").exists()


@pytest.mark.parametrize("mutation", ["signature", "package", "setup", "pin", "missing_pin", "http", "credentials", "query",
                                       "redirect_origin", "private_access", "stable_channel", "notes", "version", "readiness", "string_flag"])
def test_invalid_beta_publication_is_rejected_before_output(candidate, mutation):
    folder, _, receipt = candidate
    if mutation == "signature":
        path = folder / "manifest.json"
        manifest = json.loads(path.read_text())
        manifest["signature"] = base64.b64encode(bytes(64)).decode()
        path.write_text(json.dumps(manifest), encoding="utf-8")
    elif mutation in ("package", "setup"):
        path = folder / ("ApolloProject.Apollo-1.0.1-beta-full.nupkg" if mutation == "package" else "ApolloProject.Apollo-beta-Setup.exe")
        path.write_bytes(b"changed artifact")
    elif mutation == "pin":
        point = bytearray(base64.b64decode(receipt["updateConfig"]["publicSpki"]))
        point[-1] ^= 1
        receipt["updateConfig"]["publicSpki"] = base64.b64encode(point).decode()
    elif mutation == "missing_pin": receipt["updateConfig"]["publicSpki"] = ""
    elif mutation == "http": receipt["updateConfig"]["manifestUrl"] = "http://updates.example.test/beta/manifest.json"
    elif mutation == "credentials": receipt["updateConfig"]["manifestUrl"] = "https://user:pass@updates.example.test/beta/manifest.json"
    elif mutation == "query": receipt["updateConfig"]["manifestUrl"] += "?token=test"
    elif mutation == "redirect_origin": receipt["updateConfig"]["manifestUrl"] = "https://other.example.test/beta/manifest.json"
    elif mutation == "private_access": receipt["updateConfig"]["accessTeam"] = "private-team"
    elif mutation == "stable_channel": receipt["updateConfig"]["channel"] = "stable"
    elif mutation == "notes": receipt["notes"] = ["Different notes"]
    elif mutation == "version": receipt["version"] = "1.0.2"
    elif mutation == "readiness": receipt["customerReleaseReady"] = True
    elif mutation == "string_flag": receipt["unsignedBeta"] = "true"
    result = publish(candidate)
    assert result.returncode != 0
    assert not (folder / "publication").exists()


def test_native_verification_rejects_wrong_channel_and_private_key_options(candidate):
    folder, signer, receipt = candidate
    command = [str(signer), "--verify-manifest", str(folder / "manifest.json"), "--public-spki", receipt["updateConfig"]["publicSpki"],
               "--package", str(folder / "ApolloProject.Apollo-1.0.1-beta-full.nupkg")]
    result = subprocess.run([*command, "--channel", "stable"], capture_output=True, text=True, timeout=30)
    assert result.returncode != 0 and "not for this Apollo installation" in result.stderr
    result = subprocess.run([*command, "--channel", "beta", "--key", "Apollo.Update.MustNotBeCreated"], capture_output=True, text=True, timeout=30)
    assert result.returncode != 0 and "cannot create/use a private key" in result.stderr
