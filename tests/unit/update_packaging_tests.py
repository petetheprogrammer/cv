"""Exercise the real private-installer guard without packaging or starting hardware."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

import pytest

ROOT = Path(__file__).resolve().parents[2]
pytestmark = pytest.mark.skipif(sys.platform != "win32", reason="Windows PowerShell packaging boundary")


def child_environment(folder, foreign_modules):
    env = os.environ.copy()
    if foreign_modules:
        # Reproduce pwsh -> Python -> powershell.exe module inheritance without
        # installing another shell or changing the user's environment/modules.
        modules = folder / "foreign-pwsh-modules"
        for name in ("Microsoft.PowerShell.Utility", "Microsoft.PowerShell.Archive"):
            module = modules / name
            module.mkdir(parents=True)
            (module / f"{name}.psd1").write_text("@{ModuleVersion='7.0.0'; PowerShellVersion='7.0'; FunctionsToExport=@('Get-FileHash','Expand-Archive')}\n")
        env["PSModulePath"] = str(modules) + os.pathsep + env.get("PSModulePath", "")
    return env


@pytest.mark.parametrize("foreign_modules", [False, True])
@pytest.mark.parametrize("name", ["../escaped.txt", "Apollo/../escaped.txt", "Apollo/C:/bad", "Apollo/NUL.txt", "Apollo/trailing. /file", "Apollo//bad", "Other/file", "Apollo/./bad"])
def test_unsafe_zip_names_rejected_before_extraction(name, foreign_modules):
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
                                 "-OutputDirectory", str(output), "-PrivateTest"], env=child_environment(folder, foreign_modules), capture_output=True, text=True, timeout=30)
        assert result.returncode != 0
        assert "Unsafe or ambiguous archive entry" in result.stderr
        assert not output.exists()


def test_valid_archive_reaches_distribution_guard_with_foreign_modules():
    with tempfile.TemporaryDirectory(prefix="apollo-update-packaging-") as scratch:
        folder = Path(scratch)
        commit = "b" * 40
        archive = folder / f"Apollo-{commit}.zip"
        with zipfile.ZipFile(archive, "w") as package:
            package.writestr("Apollo/distribution-policy.json", json.dumps({"ownerDevelopment": True, "customerReleaseReady": False}))
        archive.with_suffix(".json").write_text(json.dumps({"commit": commit, "sha256": hashlib.sha256(archive.read_bytes()).hexdigest()}))
        output = folder / "candidate"
        result = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "tools/package-updater.ps1"),
                                 "-VerifiedArchive", str(archive), "-Commit", commit, "-Version", "1.0.0", "-Notes", "fixture",
                                 "-OutputDirectory", str(output), "-PrivateTest"], env=child_environment(folder, True), capture_output=True, text=True, timeout=30)
        assert result.returncode != 0
        assert "Only explicitly non-owner, non-customer-ready test bundles" in result.stderr
        assert (output / "staging/Apollo/distribution-policy.json").is_file()


def test_unsigned_installer_requires_explicit_distribution_mode():
    result = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "tools/package-updater.ps1"),
                             "-VerifiedArchive", "missing.zip", "-Commit", "a" * 40, "-Version", "1.0.0", "-Notes", "fixture",
                             "-OutputDirectory", "must-not-exist"], capture_output=True, text=True, timeout=30)
    assert result.returncode != 0
    assert "Choose exactly one mode" in result.stderr


@pytest.mark.parametrize("options,message", [
    (["-UnsignedBeta"], "Unsigned beta requires the beta channel"),
    (["-UnsignedBeta", "-Channel", "stable"], "Unsigned beta requires the beta channel"),
    (["-UnsignedBeta", "-Channel", "staging"], "Unsigned beta requires the beta channel"),
    (["-PrivateTest", "-UnsignedBeta", "-Channel", "beta"], "Choose exactly one mode"),
    (["-PrivateTest", "-Channel", "beta"], "requires explicit -UnsignedBeta"),
    (["-UnsignedBeta", "-Channel", "beta", "-WindowsSigningMetadata", "missing.json"], "no Windows publisher-signing options"),
])
def test_beta_packaging_cannot_change_other_release_modes(options, message, tmp_path):
    output = tmp_path / "candidate"
    result = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "tools/package-updater.ps1"),
                             "-VerifiedArchive", "missing.zip", "-Commit", "a" * 40, "-Version", "1.0.0", "-Notes", "fixture",
                             "-OutputDirectory", str(output), *options], capture_output=True, text=True, timeout=30)
    assert result.returncode != 0
    assert message in result.stderr
    assert not output.exists()
