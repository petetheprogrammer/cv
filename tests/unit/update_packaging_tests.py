"""Exercise the real private-installer guard without packaging or starting hardware."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

import pytest

ROOT = Path(__file__).resolve().parents[2]
pytestmark = pytest.mark.skipif(sys.platform != "win32", reason="Windows PowerShell packaging boundary")


@pytest.mark.parametrize("name", ["../escaped.txt", "Apollo/../escaped.txt", "Apollo/C:/bad", "Apollo/NUL.txt", "Apollo/trailing. /file", "Apollo//bad", "Other/file", "Apollo/./bad"])
def test_unsafe_zip_names_rejected_before_extraction(name):
    with tempfile.TemporaryDirectory(prefix="apollo-update-packaging-") as scratch:
        folder = Path(scratch)
        commit = "a" * 40  # Explicit synthetic test receipt; never a distributed artifact.
        archive = folder / f"Apollo-{commit}.zip"
        with zipfile.ZipFile(archive, "w") as package:
            package.writestr(name, "inert fixture")
        archive.with_suffix(".json").write_text(json.dumps({"commit": commit, "sha256": hashlib.sha256(archive.read_bytes()).hexdigest()}))
        output = folder / "candidate"
        result = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "tools/package-updater.ps1"),
                                 "-VerifiedArchive", str(archive), "-Commit", commit, "-Version", "1.0.0", "-Notes", "fixture",
                                 "-OutputDirectory", str(output), "-PrivateTest"], capture_output=True, text=True, timeout=30)
        assert result.returncode != 0
        assert "Unsafe or ambiguous archive entry" in result.stderr
        assert not output.exists()


def test_unsigned_installer_requires_explicit_private_test():
    result = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "tools/package-updater.ps1"),
                             "-VerifiedArchive", "missing.zip", "-Commit", "a" * 40, "-Version", "1.0.0", "-Notes", "fixture",
                             "-OutputDirectory", "must-not-exist"], capture_output=True, text=True, timeout=30)
    assert result.returncode != 0
    assert "Only explicitly private test installers are supported" in result.stderr
