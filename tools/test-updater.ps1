param([string]$OutputDirectory, [string]$BuildDirectory, [string]$QtRoot,
      [ValidateSet('stable','beta')][string]$Channel = 'stable')
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (!$OutputDirectory) { $OutputDirectory = Join-Path $repo ('artifacts/updater-' + [guid]::NewGuid().ToString('N')) }
$root = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $root) { throw 'Use a new, isolated output directory.' }
New-Item -ItemType Directory -Path $root | Out-Null
if (!$BuildDirectory) { $BuildDirectory = Join-Path $repo 'build' }
if (!$QtRoot) { $QtRoot = Join-Path $repo '.deps/Qt' }
$qt = Join-Path $QtRoot '6.11.3/mingw_64'
$env:PATH = "$qt/bin;$QtRoot/Tools/mingw1310_64/bin;$env:PATH"
$vpk = Join-Path $repo '.deps/velopack/1.2.161/vpk/tools/net10.0/any/vpk.dll'
if (!(Test-Path -LiteralPath $vpk)) { throw 'Run tools/prepare-updater.ps1 -PackTool first.' }
$pack = Join-Path $root 'pack'
New-Item -ItemType Directory -Path $pack | Out-Null
Copy-Item -LiteralPath "$BuildDirectory/update_fixture.exe" -Destination "$pack/Apollo.exe"
Copy-Item -LiteralPath "$BuildDirectory/velopack_libc_win_x64_msvc.dll" -Destination $pack
& "$qt/bin/windeployqt.exe" --no-translations --no-opengl-sw --no-system-d3d-compiler --compiler-runtime "$pack/Apollo.exe"
if ($LASTEXITCODE -ne 0) { throw 'Fixture Qt deployment failed.' }
Copy-Item -LiteralPath "$qt/plugins/platforms/qoffscreen.dll" -Destination "$pack/platforms"
# Inert padding makes cancellation/progress observable without fetching a large app.
$padding = New-Object byte[] (16MB)
$random = [Security.Cryptography.RandomNumberGenerator]::Create()
$random.GetBytes($padding); $random.Dispose()
New-Item -ItemType Directory -Path "$pack/python-runtime" | Out-Null
[IO.File]::WriteAllBytes("$pack/python-runtime/inert-test-runtime.bin", $padding)
$notes = 'Local updater fixture. No hardware or customer data.'
[IO.File]::WriteAllText("$root/notes.md", $notes)
foreach ($version in @('1.0.0','1.0.1')) {
    [IO.File]::WriteAllText("$pack/fixture-version.txt", $version)
    & dotnet $vpk pack --packId ApolloProject.Apollo --packVersion $version --packDir $pack --mainExe Apollo.exe --packTitle 'Apollo isolated updater test' --channel $Channel --runtime win-x64 --delta None --releaseNotes "$root/notes.md" --outputDir "$root/releases-$version" --shortcuts None
    if ($LASTEXITCODE -ne 0) { throw "Fixture packaging failed for $version." }
}
$portable = @(Get-ChildItem -LiteralPath "$root/releases-1.0.0" -Filter '*Portable.zip')
if ($portable.Count -ne 1) { throw 'Portable fixture missing.' }
Expand-Archive -LiteralPath $portable[0].FullName -DestinationPath "$root/install"
if (!(Test-Path -LiteralPath "$root/install/current/Apollo.exe")) { throw 'Unexpected portable installation layout.' }
$key = 'Apollo.AutomatedTest.UpdateFixture.' + [guid]::NewGuid().ToString('N')
$oldPlatform = $env:QT_QPA_PLATFORM
try {
    $spki = & "$BuildDirectory/apollo_sign_update.exe" --key $key --public-key
    if ($LASTEXITCODE -ne 0) { throw 'Test signing key failed.' }
    $package = @(Get-ChildItem -LiteralPath "$root/releases-1.0.1" -Filter '*-full.nupkg')[0].FullName
    [IO.File]::WriteAllText("$root/notes.json", '["Cleaner script controls","Verified download and restart"]')
    & "$BuildDirectory/apollo_sign_update.exe" --key $key --package $package --version 1.0.1 --url ([uri]$package).AbsoluteUri --sequence 1 --notes "$root/notes.json" --out "$root/manifest.json" --local-test --channel $Channel
    if ($LASTEXITCODE -ne 0) { throw 'Local feed signing failed.' }
    New-Item -ItemType Directory -Path "$root/user-data" | Out-Null
    [IO.File]::WriteAllText("$root/user-data/settings.ini", "[test]`nkeep=true`n")
    [IO.File]::WriteAllText("$root/user-data/model.pt", 'User model sentinel - not a real model')
    $before = Get-FileHash -LiteralPath "$root/user-data/settings.ini","$root/user-data/model.pt"
    $env:QT_QPA_PLATFORM = 'offscreen'
    foreach ($mode in @('corrupt','cancel','ready-only','apply')) {
        if ($mode -eq 'corrupt') {
            $stream = [IO.File]::Open($package, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
            $stream.Position = 0; $originalByte = $stream.ReadByte(); $stream.Position = 0; $stream.WriteByte($originalByte -bxor 1); $stream.Dispose()
        }
        $configuration = @{manifest=([uri]"$root/manifest.json").AbsoluteUri;spki=([string]$spki).Trim();mode=$mode;evidence="$mode.json";channel=$Channel}
        [IO.File]::WriteAllText("$root/test-config.json", ($configuration | ConvertTo-Json))
        $process = Start-Process -FilePath "$root/install/current/Apollo.exe" -WindowStyle Hidden -PassThru
        if (!$process.WaitForExit(65000)) { $process.Kill(); throw "Fixture $mode timed out." }
        if ($process.ExitCode -ne 0) { throw "Fixture $mode failed: $(Get-Content -Raw -LiteralPath "$root/$mode.json" -ErrorAction SilentlyContinue)" }
        if ($mode -eq 'corrupt') {
            if ((Get-Content -Raw -LiteralPath "$root/corrupt.json" | ConvertFrom-Json).state -ne 'corrupt-download-rejected') { throw 'Corrupt download was not rejected.' }
            $stream = [IO.File]::Open($package, [IO.FileMode]::Open, [IO.FileAccess]::Write, [IO.FileShare]::None)
            $stream.WriteByte($originalByte); $stream.Dispose()
        }
        if ($mode -eq 'apply') {
            $deadline = [DateTime]::UtcNow.AddSeconds(45)
            do {
                Start-Sleep -Milliseconds 300
                $result = Get-Content -Raw -LiteralPath "$root/apply.json" | ConvertFrom-Json
            } while ($result.state -ne 'updated-and-restarted' -and [DateTime]::UtcNow -lt $deadline)
            if ($result.state -ne 'updated-and-restarted' -or $result.version -ne '1.0.1') { throw 'Updated app did not restart successfully.' }
        }
        if ($mode -eq 'cancel' -and (Get-Content -Raw -LiteralPath "$root/cancel.json" | ConvertFrom-Json).state -ne 'download-cancelled') { throw 'Cancellation evidence is missing.' }
        if ($mode -eq 'ready-only' -and (Get-Content -Raw -LiteralPath "$root/ready-only.json" | ConvertFrom-Json).state -ne 'verified-ready') { throw 'Verified package-lock evidence is missing.' }
    }
    foreach ($file in $before) { if ((Get-FileHash -LiteralPath $file.Path).Hash -ne $file.Hash) { throw 'User data changed during update.' } }
    # A second isolated install exercises the cold-start gate and automatic handoff.
    $startupRoot = Join-Path $root 'startup'
    Expand-Archive -LiteralPath $portable[0].FullName -DestinationPath "$startupRoot/install"
    New-Item -ItemType Directory -Path "$startupRoot/user-data" | Out-Null
    Copy-Item -LiteralPath "$root/user-data/settings.ini","$root/user-data/model.pt" -Destination "$startupRoot/user-data"
    foreach ($mode in @('startup-exit','startup-offline','startup-apply')) {
        $manifestPath = if ($mode -eq 'startup-offline') { "$root/unavailable.json" } else { "$root/manifest.json" }
        $configuration = @{manifest=([uri]$manifestPath).AbsoluteUri;spki=([string]$spki).Trim();mode=$mode;evidence="$mode.json";channel=$Channel}
        [IO.File]::WriteAllText("$startupRoot/test-config.json", ($configuration | ConvertTo-Json))
        $process = Start-Process -FilePath "$startupRoot/install/current/Apollo.exe" -WindowStyle Hidden -PassThru
        if (!$process.WaitForExit(65000)) { $process.Kill(); throw "Fixture $mode timed out." }
        if ($process.ExitCode -ne 0) { throw "Fixture $mode failed: $(Get-Content -Raw -LiteralPath "$startupRoot/$mode.json" -ErrorAction SilentlyContinue)" }
        $expected = switch ($mode) { 'startup-exit' { 'startup-exited' } 'startup-offline' { 'startup-offline-blocked' } 'startup-apply' { 'updated-and-restarted' } }
        $deadline = [DateTime]::UtcNow.AddSeconds(45)
        do {
            Start-Sleep -Milliseconds 300
            $result = Get-Content -Raw -LiteralPath "$startupRoot/$mode.json" | ConvertFrom-Json
        } while ($result.state -ne $expected -and [DateTime]::UtcNow -lt $deadline)
        if ($result.state -ne $expected) { throw "Missing startup evidence for $mode." }
        if ($mode -eq 'startup-apply' -and $result.version -ne '1.0.1') { throw 'Startup update did not restart the new version.' }
    }
    foreach ($file in $before) {
        if ((Get-FileHash -LiteralPath (Join-Path "$startupRoot/user-data" ([IO.Path]::GetFileName($file.Path)))).Hash -ne $file.Hash) { throw 'User data changed during startup update.' }
    }
    # Real controller download/reconstruction, fallback, cancellation and restart
    # over verified loopback TLS, with a disposable process-local test CA.
    python "$repo/tests/integration/reuse_update.py" --root "$root/reuse" --portable $portable[0].FullName --base "$root/releases-1.0.0/ApolloProject.Apollo-1.0.0-$Channel-full.nupkg" --target $package --signer "$BuildDirectory/apollo_sign_update.exe" --key $key --spki ([string]$spki).Trim() --channel $Channel
    if ($LASTEXITCODE -ne 0) { throw 'Reused-runtime update integration failed.' }
    # Prepare the exact private-host layout, without publishing or claiming public HTTPS acceptance.
    $origin = if ($Channel -eq 'beta') { 'https://updates.example.test/beta/' } else { 'https://updates-staging.sleetvision.com/' }
    & "$BuildDirectory/apollo_sign_update.exe" --key $key --package $package --version 1.0.1 --url ($origin + [IO.Path]::GetFileName($package)) --sequence 2 --notes "$root/notes.json" --out "$root/https-manifest.json" --channel $Channel
    if ($LASTEXITCODE -ne 0) { throw 'HTTPS-addressed test manifest signing failed.' }
    $installer = "$root/releases-1.0.1/ApolloProject.Apollo-$Channel-Setup.exe"
    if ($Channel -eq 'beta') {
        # Synthetic receipt is confined to this harmless fixture; not a customer artifact.
        $candidate = @{schema=2;commit=('a'*40);archiveSha256=('b'*64);version='1.0.1';channel='beta';unsignedBeta=$true;privateTest=$false;windowsSigned=$false;customerReleaseReady=$false;
            notes=@('Cleaner script controls','Verified download and restart');updateConfig=@{version='1.0.1';channel='beta';manifestUrl=($origin+'manifest.json');publicSpki=([string]$spki).Trim();accessTeam='';accessAudience=''};
            files=@(@{file=[IO.Path]::GetFileName($package);sha256=(Get-FileHash -LiteralPath $package).Hash.ToLowerInvariant()},@{file=[IO.Path]::GetFileName($installer);sha256=(Get-FileHash -LiteralPath $installer).Hash.ToLowerInvariant()})}
        [IO.File]::WriteAllText("$root/candidate.json", ($candidate | ConvertTo-Json -Depth 5))
        & "$repo/tools/New-UpdatePublication.ps1" -UnsignedBeta -CandidateDirectory $root -VerifierPath "$BuildDirectory/apollo_sign_update.exe" -Manifest "$root/https-manifest.json" -Package $package -Installer $installer -OutputDirectory "$root/publication"
    } else {
        & "$repo/tools/New-UpdatePublication.ps1" -PrivateTest -Manifest "$root/https-manifest.json" -Package $package -Installer $installer -OutputDirectory "$root/publication"
    }
    [IO.File]::WriteAllText("$root/summary.json", (@{passed=$true;channel=$Channel;from='1.0.0';to='1.0.1';corruptionRejected=$true;verifiedPackageLocked=$true;cancel=$true;busyGuard=$true;userDataPreserved=$true;restart=$true;startupExit=$true;startupOfflineBlocked=$true;startupUpdateAndRestart=$true} | ConvertTo-Json))
    Write-Output "Local update passed. Evidence: $root"
} finally {
    $env:QT_QPA_PLATFORM = $oldPlatform
    & "$BuildDirectory/apollo_sign_update.exe" --key $key --delete-test-key
}
