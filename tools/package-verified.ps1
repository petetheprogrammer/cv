param([Parameter(Mandatory=$true)][ValidatePattern('^[a-f0-9]{40}$')][string]$Commit, [string]$BundleRoot)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$bundle = if ($BundleRoot) { (Resolve-Path -LiteralPath $BundleRoot).Path } else { Join-Path $repo 'dist/Apollo' }
if (!(Test-Path -LiteralPath "$bundle/Apollo.exe")) { throw 'Build and deploy the tested bundle first.' }
if ((Get-Item -LiteralPath $bundle).Attributes -band [IO.FileAttributes]::ReparsePoint -or
    (Get-ChildItem -LiteralPath $bundle -Recurse -Force | Where-Object {$_.Attributes -band [IO.FileAttributes]::ReparsePoint})) { throw 'Customer archives require real staged files, not local runtime junctions or links.' }
& (Join-Path $PSScriptRoot 'Assert-ControllerDistribution.ps1') -BundleRoot $bundle
& (Join-Path $PSScriptRoot 'Assert-InternalToolsDistribution.ps1') -BundleRoot $bundle
$policy = Get-Content -Raw -LiteralPath "$bundle/distribution-policy.json" | ConvertFrom-Json
if ($policy.ownerDevelopment -ne $false -or $policy.commercialEngineAvailable -ne $true -or $policy.customerReleaseReady -ne $false) { throw 'Only an explicitly non-commercial-ready, non-owner native-engine staging bundle may be packaged.' }
& (Join-Path $PSScriptRoot 'Assert-ProtectedPythonDistribution.ps1') -BundleRoot $bundle
# Packaging the entire workspace is forbidden. Only CMake-installed allowlisted assets.
$forbidden = @(Get-ChildItem -LiteralPath $bundle -Recurse -File | Where-Object {
    $_.Extension -in @('.log','.pfx','.pem','.key','.dpapi','.pt','.onnx','.safetensors','.ini','.mp4','.avi','.gpc','.gph','.gps','.gbc') -or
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
if ((Get-Item -LiteralPath $archive).Length -gt 2147483648) { throw 'Desktop archive exceeds the 2 GiB verification limit; reduce the runtime before release.' }
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $archive).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$archive.sha256", "$hash  Apollo-$Commit.zip`n")
[IO.File]::WriteAllText((Join-Path $out "Apollo-$Commit.json"), (@{commit=$Commit;sha256=$hash;artifact="Apollo-$Commit.zip";gpuVerified=$false;physicalTitanVerified=$false;commercialEngineAvailable=$true;customerReleaseReady=$false} | ConvertTo-Json))
Write-Output "Versioned staging artifact: $archive"
