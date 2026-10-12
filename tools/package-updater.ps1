param(
    [Parameter(Mandatory=$true)][string]$VerifiedArchive,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-f0-9]{40}$')][string]$Commit,
    [Parameter(Mandatory=$true)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version,
    [Parameter(Mandatory=$true)][string[]]$Notes,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [ValidateSet('stable','staging','beta')][string]$Channel = 'stable',
    [switch]$PrivateTest,
    [switch]$UnsignedBeta,
    [string]$WindowsSigningMetadata,
    [string]$ExpectedPublisherSubject
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if ($PrivateTest.IsPresent -eq $UnsignedBeta.IsPresent) { throw 'Choose exactly one mode: -PrivateTest or -UnsignedBeta. Stable customer promotion remains separate.' }
if ($UnsignedBeta -and ($Channel -cne 'beta' -or $WindowsSigningMetadata -or $ExpectedPublisherSubject)) { throw 'Unsigned beta requires the beta channel and no Windows publisher-signing options.' }
if ($Channel -ceq 'beta' -and !$UnsignedBeta) { throw 'The beta channel requires explicit -UnsignedBeta packaging.' }
# pwsh -> Python -> powershell.exe can inherit incompatible PowerShell 7 module
# paths. Load this engine's inbox modules explicitly, without changing the
# caller's environment, installing modules, or bypassing the archive/hash checks.
foreach ($module in @('Microsoft.PowerShell.Utility', 'Microsoft.PowerShell.Archive')) {
    Import-Module (Join-Path $PSHOME "Modules/$module/$module.psd1") -ErrorAction Stop
}
. (Join-Path $PSScriptRoot 'WindowsSigning.ps1')
if (@(Get-ChildItem Env: | Where-Object { $_.Name -like 'VPK_*' }).Count) { throw 'Remove inherited VPK_* overrides before packaging.' }
$signing = $null
if ($WindowsSigningMetadata) {
    if ($env:GITHUB_EVENT_NAME -like 'pull_request*') { throw 'Publisher signing is forbidden in pull request jobs.' }
    if (!$ExpectedPublisherSubject -or $ExpectedPublisherSubject.Length -gt 512 -or $ExpectedPublisherSubject -match '[\r\n]') { throw 'An exact expected certificate subject is required for signed candidates.' }
    $signing = Read-ApolloSigningMetadata $WindowsSigningMetadata
} elseif ($ExpectedPublisherSubject) { throw 'Publisher verification requires signing metadata.' }
$archive = (Resolve-Path -LiteralPath $VerifiedArchive).Path
if ([IO.Path]::GetFileName($archive) -ne "Apollo-$Commit.zip") { throw 'Use the exact commit-addressed ZIP from verification.' }
$receipt = Get-Content -Raw -LiteralPath ([IO.Path]::ChangeExtension($archive, 'json')) | ConvertFrom-Json
if ($receipt.commit -ne $Commit -or $receipt.sha256 -ne (Get-FileHash -LiteralPath $archive).Hash.ToLowerInvariant()) { throw 'Verified archive receipt/checksum mismatch.' }
if ($Notes.Count -lt 1 -or $Notes.Count -gt 2 -or @($Notes | Where-Object { !$_.Trim() -or $_.Length -gt 200 -or $_ -match '[\r\n]' }).Count) { throw 'Provide one or two short, single-line release notes.' }
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw 'Release candidates are immutable. Choose a new output directory.' }
# Reject unsafe archive paths before extraction; a checksum receipt is not a path-safety guarantee.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead($archive)
try {
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($entry in $zip.Entries) {
        $name = $entry.FullName.Replace('\','/')
        $parts = $name.TrimEnd('/').Split('/')
        if ($parts[0] -cne 'Apollo' -or $parts.Count -lt 2 -or $parts -contains '..' -or $parts -contains '.' -or
            $parts -contains '' -or $name -match '[:\x00-\x1f]' -or !$seen.Add($name) -or
            @($parts | Where-Object { $_ -match '[. ]$' -or $_ -match '^(?i:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)' }).Count -or
            (($entry.ExternalAttributes -shr 16) -band 0xF000) -eq 0xA000) { throw 'Unsafe or ambiguous archive entry.' }
    }
} finally { $zip.Dispose() }
New-Item -ItemType Directory -Path $output | Out-Null
Expand-Archive -LiteralPath $archive -DestinationPath "$output/staging"
$bundle = "$output/staging/Apollo"
$policy = Get-Content -Raw -LiteralPath "$bundle/distribution-policy.json" | ConvertFrom-Json
if ($policy.ownerDevelopment -isnot [bool] -or $policy.ownerDevelopment -ne $false -or
    $policy.customerReleaseReady -isnot [bool] -or $policy.customerReleaseReady -ne $false) { throw 'Only explicitly non-owner, non-customer-ready test bundles may be packaged.' }
& (Join-Path $PSScriptRoot 'Assert-InternalToolsDistribution.ps1') -BundleRoot $bundle
& (Join-Path $PSScriptRoot 'Assert-ControllerDistribution.ps1') -BundleRoot $bundle
if ($UnsignedBeta) {
    if ($policy.commercialEngineAvailable -isnot [bool] -or !$policy.commercialEngineAvailable) { throw 'Beta packaging requires the licensed native engine distribution.' }
    & (Join-Path $PSScriptRoot 'Assert-ProtectedPythonDistribution.ps1') -BundleRoot $bundle
    $forbidden = @(Get-ChildItem -LiteralPath $bundle -Recurse -Force | Where-Object {
        ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        (!$_.PSIsContainer -and ($_.Extension -in @('.log','.pfx','.pem','.key','.dpapi','.pt','.onnx','.safetensors','.ini','.mp4','.avi','.gpc','.gph','.gps','.gbc') -or $_.Name -match '^(auth|credentials|apollo-staging)\.json$'))
    })
    if ($forbidden.Count) { throw 'Beta bundle contains private, plaintext model, machine-specific or linked files.' }
}
$build = Get-Content -Raw -LiteralPath "$bundle/update-config.json" | ConvertFrom-Json
if ($build.version -ne $Version -or $build.channel -ne $Channel) { throw 'Package version/channel must match the compiled desktop.' }
if ($UnsignedBeta) {
    . (Join-Path $PSScriptRoot 'UpdateReleasePolicy.ps1')
    $null = Assert-ApolloBetaUpdateConfig $build
}
$hasAccessHelper = !!($build.accessTeam -or $build.accessAudience)
if ($hasAccessHelper) {
    if ($Channel -ne 'staging' -or !$build.accessTeam -or !$build.accessAudience -or
        (Get-FileHash -LiteralPath "$bundle/cloudflared-access.exe").Hash.ToLowerInvariant() -ne 'f096265ec2fcbe9bb6e2d64268db167ced3fcbb83d894bdb9e2fcdb26f2ea7e2') { throw 'Invalid private Access build or helper.' }
}
if ((Get-FileHash -LiteralPath "$bundle/velopack_libc_win_x64_msvc.dll").Hash.ToLowerInvariant() -ne '3387c5f362501374b2f2d942466c3ec565ac573ec24e3d6e7679c0b8e7828b12') { throw 'Update runtime mismatch.' }
$vpk = Join-Path $repo '.deps/velopack/1.2.161/vpk/tools/net10.0/any/vpk.dll'
if (!(Test-Path -LiteralPath $vpk)) { throw 'Run tools/prepare-updater.ps1 -PackTool first.' }
[IO.File]::WriteAllText("$output/notes.md", (($Notes | ForEach-Object { '- ' + $_ }) -join "`n"))
[IO.File]::WriteAllText("$output/notes.json", (ConvertTo-Json -InputObject @($Notes)))
$signArgs = @()
if ($signing) {
    # Public metadata only, normalized to a safe path before Velopack invokes signtool.
    if ($output -match '[%&|<>^!"\r\n]') { throw 'Signing output path contains unsupported shell metacharacters.' }
    [IO.File]::WriteAllText("$output/windows-signing.json", ($signing | ConvertTo-Json))
    $signArgs = @('--azureTrustedSignFile', "$output/windows-signing.json", '--signParallel', '2', '--signExclude', '(?i)(?:\.dll$|[\\/]cloudflared-access\.exe$)')
}
$title = if ($UnsignedBeta) { 'Apollo Beta' } else { 'Apollo private test' }
& dotnet $vpk pack --packId ApolloProject.Apollo --packVersion $Version --packDir $bundle --mainExe Apollo.exe --packTitle $title --channel $Channel --runtime win-x64 --delta None --icon "$repo/assets/branding/apollo.ico" --releaseNotes "$output/notes.md" --outputDir "$output/packages" @signArgs
if ($LASTEXITCODE -ne 0) { throw 'Updater packaging failed.' }
foreach ($name in @("ApolloProject.Apollo-$Version-$Channel-full.nupkg", "ApolloProject.Apollo-$Channel-Setup.exe")) {
    if ((Get-Item -LiteralPath "$output/packages/$name").Length -gt 2147483648) { throw 'Release exceeds the 2 GiB delivery limit; reduce runtime/package size before publication.' }
}
if ($signing) {
    Assert-ApolloSignedPackage "$output/packages/ApolloProject.Apollo-$Version-$Channel-full.nupkg" "$output/packages/ApolloProject.Apollo-$Channel-Setup.exe" $ExpectedPublisherSubject "$output/signature-verification" $hasAccessHelper
}
$packages = @(Get-ChildItem -LiteralPath "$output/packages" -File | ForEach-Object { @{file=$_.Name;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant()} })
[IO.File]::WriteAllText("$output/candidate.json", (@{schema=2;commit=$Commit;version=$Version;channel=$Channel;files=$packages;privateTest=$PrivateTest.IsPresent;unsignedBeta=$UnsignedBeta.IsPresent;windowsSigned=($null -ne $signing);publicRelease=$false;customerReleaseReady=$false;notes=$Notes;updateConfig=$build;archiveSha256=$receipt.sha256} | ConvertTo-Json -Depth 5))
Write-Output "Local release candidate prepared at $output. Publisher signature verified: $($null -ne $signing). Nothing was published. Existing owner promotion and customer-readiness gates still apply."
