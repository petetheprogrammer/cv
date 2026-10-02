param([Parameter(Mandatory=$true)][ValidatePattern('^[a-f0-9]{40}$')][string]$Commit)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$bundle = Join-Path $repo 'dist/Apollo'
if (!(Test-Path -LiteralPath "$bundle/Apollo.exe")) { throw 'Build and deploy the tested bundle first.' }
# Packaging the entire workspace is forbidden. Only CMake-installed allowlisted assets.
$forbidden = @(Get-ChildItem -LiteralPath $bundle -Recurse -File | Where-Object {
    $_.Extension -in @('.log','.pfx','.pem','.key','.pt','.onnx','.safetensors','.ini','.mp4','.avi') -or
    $_.Name -match '^(auth|credentials|apollo-staging)\.json$'
})
if ($forbidden.Count) { throw 'Bundle contains development, machine-specific or sensitive files. Use a clean install directory.' }
$scratch = Join-Path ([IO.Path]::GetTempPath()) ('apollo-package-smoke-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $scratch | Out-Null
$process = Start-Process -FilePath "$bundle/Apollo.exe" -ArgumentList @('--smoke-test', ('"' + $scratch + '"')) -PassThru -WindowStyle Hidden
if (!$process.WaitForExit(30000)) { $process.Kill(); throw 'Packaged desktop smoke test timed out.' }
if ($process.ExitCode -ne 0) { throw 'Packaged desktop smoke test failed.' }
$out = Join-Path $repo 'artifacts/release'
New-Item -ItemType Directory -Force -Path $out | Out-Null
$archive = Join-Path $out "Apollo-$Commit.zip"
if (Test-Path -LiteralPath $archive) { throw 'A versioned artifact already exists; do not overwrite it.' }
Compress-Archive -LiteralPath $bundle -DestinationPath $archive
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $archive).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$archive.sha256", "$hash  Apollo-$Commit.zip`n")
[IO.File]::WriteAllText((Join-Path $out "Apollo-$Commit.json"), (@{commit=$Commit;sha256=$hash;artifact="Apollo-$Commit.zip";gpuVerified=$false;physicalTitanVerified=$false;customerReleaseReady=$false} | ConvertTo-Json))
Write-Output "Versioned staging artifact: $archive"
