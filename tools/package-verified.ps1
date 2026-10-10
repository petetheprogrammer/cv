param([Parameter(Mandatory=$true)][ValidatePattern('^[a-f0-9]{40}$')][string]$Commit, [string]$BundleRoot)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$bundle = if ($BundleRoot) { (Resolve-Path -LiteralPath $BundleRoot).Path } else { Join-Path $repo 'dist/Apollo' }
if (!(Test-Path -LiteralPath "$bundle/Apollo.exe")) { throw 'Build and deploy the tested bundle first.' }
& (Join-Path $PSScriptRoot 'Assert-ControllerDistribution.ps1') -BundleRoot $bundle
& (Join-Path $PSScriptRoot 'Assert-InternalToolsDistribution.ps1') -BundleRoot $bundle
$policy = Get-Content -Raw -LiteralPath "$bundle/distribution-policy.json" | ConvertFrom-Json
if ($policy.ownerDevelopment -ne $false -or $policy.commercialEngineAvailable -ne $true -or $policy.customerReleaseReady -ne $false) { throw 'Only an explicitly non-commercial-ready, non-owner native-engine staging bundle may be packaged.' }
# Fixed distribution inputs, not a filename-based runtime licensing classifier.
$scripts = @{
    'aim_engine.py'='distribution/customer-scripts/aim_engine.py'; 'green_meter.py'='distribution/customer-scripts/green_meter.py'
    'minecraft_fishing.py'='scripts/cv/minecraft_fishing.py'; 'frame_diagnostic.py'='scripts/cv/frame_diagnostic.py'
    'mlb_auto_swing.py'='distribution/customer-scripts/mlb_auto_swing.py'
    'rectangle_detection.py'='scripts/cv/rectangle_detection.py'; 'detection_recording.py'='scripts/cv/detection_recording.py'
}
$installedScripts = @(Get-ChildItem -LiteralPath "$bundle/scripts/cv" -Recurse -File)
if ($installedScripts.Count -ne $scripts.Count) { throw 'Unexpected script/helper in customer bundle; owner Auto Swing sources must not be distributed.' }
foreach ($script in $installedScripts) {
    if (!$scripts.ContainsKey($script.Name) -or (Get-FileHash -LiteralPath $script.FullName).Hash -ne (Get-FileHash -LiteralPath (Join-Path $repo $scripts[$script.Name])).Hash) { throw 'Customer script allowlist/integrity mismatch.' }
}
# Packaging the entire workspace is forbidden. Only CMake-installed allowlisted assets.
$forbidden = @(Get-ChildItem -LiteralPath $bundle -Recurse -File | Where-Object {
    $_.Extension -in @('.log','.pfx','.pem','.key','.pt','.onnx','.safetensors','.ini','.mp4','.avi','.gpc','.gph','.gps','.gbc') -or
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
[IO.File]::WriteAllText((Join-Path $out "Apollo-$Commit.json"), (@{commit=$Commit;sha256=$hash;artifact="Apollo-$Commit.zip";gpuVerified=$false;physicalTitanVerified=$false;commercialEngineAvailable=$true;customerReleaseReady=$false} | ConvertTo-Json))
Write-Output "Versioned staging artifact: $archive"
