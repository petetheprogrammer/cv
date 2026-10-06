"""Offline publisher-signing configuration and fail-closed receipt checks."""
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
pytestmark = pytest.mark.skipif(sys.platform != "win32", reason="Windows signing boundary")
VALID = {"Endpoint": "https://eus.codesigning.azure.net/", "CodeSigningAccountName": "test-account", "CertificateProfileName": "test-profile"}


def validate(tmp_path, value):
    metadata = tmp_path / "metadata.json"
    metadata.write_text(json.dumps(value), encoding="utf-8")
    command = f"$ErrorActionPreference='Stop'; . '{ROOT / 'tools/WindowsSigning.ps1'}'; $result=Read-ApolloSigningMetadata '{metadata}'; if ($result.CodeSigningAccountName -ne 'test-account') {{throw 'Wrong account'}}"
    return subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", command], capture_output=True, text=True, timeout=30)


def test_public_signing_metadata_accepted_offline(tmp_path):
    result = validate(tmp_path, VALID)
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize("field,value", [
    ("Endpoint", "http://eus.codesigning.azure.net/"),
    ("Endpoint", "https://eus.codesigning.azure.net.evil.test/"),
    ("Endpoint", "https://user:password@eus.codesigning.azure.net/"),
    ("Endpoint", "https://eus.codesigning.azure.net/?token=x"),
    ("Endpoint", "https://eus.codesigning.azure.net/#fragment"),
    ("Endpoint", "https://eus.codesigning.azure.net/path"),
    ("CodeSigningAccountName", "account & command"),
    ("CertificateProfileName", "../profile"),
    ("CertificateProfileName", 42),
    ("ClientSecret", "inert-test-value"),
])
def test_unsafe_or_secret_metadata_rejected(tmp_path, field, value):
    result = validate(tmp_path, {**VALID, field: value})
    assert result.returncode != 0
    assert "Invalid public Microsoft signing" in result.stderr or "only the three public" in result.stderr
    assert "inert-test-value" not in result.stdout


def test_missing_metadata_field_rejected(tmp_path):
    result = validate(tmp_path, {"Endpoint": VALID["Endpoint"], "CodeSigningAccountName": "test-account"})
    assert result.returncode != 0
    assert "only the three public" in result.stderr


def test_unsigned_file_cannot_produce_signed_receipt(tmp_path):
    unsigned = tmp_path / "unsigned.exe"
    unsigned.write_bytes(b"inert unsigned fixture")
    command = f"$ErrorActionPreference='Stop'; . '{ROOT / 'tools/WindowsSigning.ps1'}'; Assert-ApolloPublisher '{unsigned}' 'CN=Test Publisher'"
    result = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", command], capture_output=True, text=True, timeout=30)
    assert result.returncode != 0
    assert "Windows signature, trusted timestamp or expected publisher" in result.stderr


def test_signed_file_with_wrong_publisher_rejected():
    # Use the OS's existing signed executable; never install a test certificate.
    command = f"$ErrorActionPreference='Stop'; . '{ROOT / 'tools/WindowsSigning.ps1'}'; Assert-ApolloPublisher \"$env:SystemRoot/System32/WindowsPowerShell/v1.0/powershell.exe\" 'CN=Not The Windows Publisher'"
    result = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", command], capture_output=True, text=True, timeout=30)
    assert result.returncode != 0
    assert "Windows signature, trusted timestamp or expected publisher" in result.stderr
