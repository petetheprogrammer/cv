param(
    [Parameter(Mandatory=$true)][string]$Manifest,
    [Parameter(Mandatory=$true)][string]$Package,
    [string]$Installer,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [switch]$PrivateTest,
    [switch]$UnsignedBeta,
    [string]$CandidateDirectory,
    [string]$VerifierPath
)
$ErrorActionPreference = 'Stop'
# pwsh -> Python -> powershell.exe can inherit PowerShell 7 module paths.
# Resolve Utility (including Get-FileHash) from the executing engine, just as
# packaging does; do not alter module paths or weaken integrity verification.
Import-Module (Join-Path $PSHOME 'Modules/Microsoft.PowerShell.Utility/Microsoft.PowerShell.Utility.psd1') -ErrorAction Stop
if ($PrivateTest.IsPresent -eq $UnsignedBeta.IsPresent) { throw 'Choose exactly one publication mode: -PrivateTest or -UnsignedBeta.' }
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw 'Publication directories are immutable. Choose a new directory.' }
$manifestPath = (Resolve-Path -LiteralPath $Manifest).Path
$packagePath = (Resolve-Path -LiteralPath $Package).Path
if ((Get-Item -LiteralPath $manifestPath).Length -gt 16384) { throw 'Manifest is too large.' }
$wrapper = Get-Content -Raw -Encoding UTF8 -LiteralPath $manifestPath | ConvertFrom-Json
$payload = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($wrapper.payload)) | ConvertFrom-Json
if ([Convert]::FromBase64String($wrapper.signature).Length -ne 64 -or $payload.packageId -cne 'ApolloProject.Apollo' -or
    $payload.platform -cne 'win-x64' -or $payload.channel -cnotin @('stable','staging','beta') -or
    $payload.artifact.fileName -cne [IO.Path]::GetFileName($packagePath) -or
    $payload.artifact.size -ne (Get-Item -LiteralPath $packagePath).Length -or
    $payload.artifact.sha256 -cne (Get-FileHash -LiteralPath $packagePath).Hash.ToLowerInvariant() -or
    $payload.artifact.fileName -cnotmatch '^ApolloProject\.Apollo-[0-9]+\.[0-9]+\.[0-9]+-(stable|staging|beta)-full\.nupkg$') {
    throw 'Manifest/package structure or content mismatch.'
}
$url = [uri]$payload.artifact.url
if ($PrivateTest -and ($payload.channel -ceq 'beta' -or $url.Scheme -cne 'https' -or $url.Host -cne 'updates-staging.sleetvision.com' -or $url.Port -ne 443 -or
    $url.AbsolutePath -cne ('/' + $payload.artifact.fileName) -or $url.Query -or $url.Fragment -or $url.UserInfo)) {
    throw 'Use the exact approved staging HTTPS artifact address.'
}
$inputs = @(@{source=$manifestPath;file='manifest.json'}, @{source=$packagePath;file=$payload.artifact.fileName})
if ($Installer) {
    $installerPath = (Resolve-Path -LiteralPath $Installer).Path
    $installerName = "ApolloProject.Apollo-$($payload.channel)-Setup.exe"
    if ([IO.Path]::GetFileName($installerPath) -cne $installerName) { throw 'Unexpected installer filename.' }
    $inputs += @{source=$installerPath;file=$installerName}
}
if ($UnsignedBeta) {
    if (!$CandidateDirectory -or !$VerifierPath -or !$Installer) { throw 'Beta publication requires the package candidate, Setup and native signature verifier.' }
    $candidatePath = Join-Path (Resolve-Path -LiteralPath $CandidateDirectory).Path 'candidate.json'
    $candidate = Get-Content -Raw -Encoding UTF8 -LiteralPath $candidatePath | ConvertFrom-Json
    if ($candidate.schema -ne 2 -or $candidate.unsignedBeta -isnot [bool] -or !$candidate.unsignedBeta -or
        $candidate.privateTest -isnot [bool] -or $candidate.privateTest -or
        $candidate.windowsSigned -isnot [bool] -or $candidate.windowsSigned -or
        $candidate.customerReleaseReady -isnot [bool] -or $candidate.customerReleaseReady -or
        $candidate.commit -cnotmatch '^[a-f0-9]{40}$' -or $candidate.archiveSha256 -cnotmatch '^[a-f0-9]{64}$' -or
        $candidate.channel -cne 'beta' -or $payload.channel -cne 'beta' -or
        $candidate.version -cne $payload.version -or $candidate.updateConfig.version -cne $payload.version -or
        (ConvertTo-Json -InputObject @($candidate.notes) -Compress) -cne (ConvertTo-Json -InputObject @($payload.notes) -Compress)) { throw 'Expected the exact unsigned beta candidate and its release notes/version.' }
    . (Join-Path $PSScriptRoot 'UpdateReleasePolicy.ps1')
    $feed = Assert-ApolloBetaUpdateConfig $candidate.updateConfig
    $expectedUrl = [uri]::new($feed, [string]$payload.artifact.fileName)
    if ($url.AbsoluteUri -cne $expectedUrl.AbsoluteUri) { throw 'Beta artifact URL must be beside its compiled HTTPS manifest feed.' }
    foreach ($entryInput in $inputs | Where-Object { $_.file -cne 'manifest.json' }) {
        $candidateRows = @($candidate.files | Where-Object { $_.file -ceq $entryInput.file })
        if ($candidateRows.Count -ne 1 -or $candidateRows[0].sha256 -cne (Get-FileHash -LiteralPath $entryInput.source).Hash.ToLowerInvariant()) { throw 'Beta package/Setup differs from the reviewed local candidate.' }
    }
    $verifier = (Resolve-Path -LiteralPath $VerifierPath).Path
    & $verifier --verify-manifest $manifestPath --public-spki $candidate.updateConfig.publicSpki --package $packagePath --channel beta
    if ($LASTEXITCODE -ne 0) { throw 'Beta manifest signature or package verification failed.' }
}
New-Item -ItemType Directory -Path $output | Out-Null
$entries = @($inputs | ForEach-Object {
    Copy-Item -LiteralPath $_.source -Destination (Join-Path $output $_.file)
    $target = Join-Path $output $_.file
    @{file=$_.file;size=(Get-Item -LiteralPath $target).Length;sha256=(Get-FileHash -LiteralPath $target).Hash.ToLowerInvariant()}
})
if ($UnsignedBeta) {
    # Recheck the copied bytes so a source changed during staging cannot acquire
    # a fresh index hash that disguises a mismatch with the approved candidate.
    foreach ($entry in $entries | Where-Object { $_.file -cne 'manifest.json' }) {
        $candidateRows = @($candidate.files | Where-Object { $_.file -ceq $entry.file })
        if ($candidateRows.Count -ne 1 -or $candidateRows[0].sha256 -cne $entry.sha256) { throw 'Beta artifacts changed while preparing publication.' }
    }
    & $verifier --verify-manifest (Join-Path $output 'manifest.json') --public-spki $candidate.updateConfig.publicSpki --package (Join-Path $output $payload.artifact.fileName) --channel beta
    if ($LASTEXITCODE -ne 0) { throw 'Copied beta publication failed signature verification.' }
}
$index = if ($UnsignedBeta) { @{schema=2;privateTest=$false;unsignedBeta=$true;files=$entries} } else { @{schema=1;privateTest=$true;files=$entries} }
[IO.File]::WriteAllText((Join-Path $output 'publication.json'), ($index | ConvertTo-Json -Depth 4))
Write-Output 'Immutable publication prepared locally. No network upload occurred. Beta signature verification passed when selected; desktop verification remains mandatory for every update.'
