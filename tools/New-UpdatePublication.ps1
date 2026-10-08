param(
    [Parameter(Mandatory=$true)][string]$Manifest,
    [Parameter(Mandatory=$true)][string]$Package,
    [string]$Installer,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [switch]$PrivateTest
)
$ErrorActionPreference = 'Stop'
if (!$PrivateTest) { throw 'Only a private test publication is supported.' }
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw 'Publication directories are immutable. Choose a new directory.' }
$manifestPath = (Resolve-Path -LiteralPath $Manifest).Path
$packagePath = (Resolve-Path -LiteralPath $Package).Path
if ((Get-Item -LiteralPath $manifestPath).Length -gt 16384) { throw 'Manifest is too large.' }
$wrapper = Get-Content -Raw -Encoding UTF8 -LiteralPath $manifestPath | ConvertFrom-Json
$payload = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($wrapper.payload)) | ConvertFrom-Json
if ([Convert]::FromBase64String($wrapper.signature).Length -ne 64 -or $payload.packageId -cne 'ApolloProject.Apollo' -or
    $payload.platform -cne 'win-x64' -or $payload.channel -cnotin @('stable','staging') -or
    $payload.artifact.fileName -cne [IO.Path]::GetFileName($packagePath) -or
    $payload.artifact.size -ne (Get-Item -LiteralPath $packagePath).Length -or
    $payload.artifact.sha256 -cne (Get-FileHash -LiteralPath $packagePath).Hash.ToLowerInvariant() -or
    $payload.artifact.fileName -cnotmatch '^ApolloProject\.Apollo-[0-9]+\.[0-9]+\.[0-9]+-(stable|staging)-full\.nupkg$') {
    throw 'Manifest/package structure or content mismatch.'
}
$url = [uri]$payload.artifact.url
if ($url.Scheme -cne 'https' -or $url.Host -cne 'updates-staging.sleetvision.com' -or $url.Port -ne 443 -or
    $url.AbsolutePath -cne ('/' + $payload.artifact.fileName) -or $url.Query -or $url.Fragment -or $url.UserInfo) {
    throw 'Use the exact approved staging HTTPS artifact address.'
}
$inputs = @(@{source=$manifestPath;file='manifest.json'}, @{source=$packagePath;file=$payload.artifact.fileName})
if ($Installer) {
    $installerPath = (Resolve-Path -LiteralPath $Installer).Path
    $installerName = "ApolloProject.Apollo-$($payload.channel)-Setup.exe"
    if ([IO.Path]::GetFileName($installerPath) -cne $installerName) { throw 'Unexpected installer filename.' }
    $inputs += @{source=$installerPath;file=$installerName}
}
New-Item -ItemType Directory -Path $output | Out-Null
$entries = @($inputs | ForEach-Object {
    Copy-Item -LiteralPath $_.source -Destination (Join-Path $output $_.file)
    $target = Join-Path $output $_.file
    @{file=$_.file;size=(Get-Item -LiteralPath $target).Length;sha256=(Get-FileHash -LiteralPath $target).Hash.ToLowerInvariant()}
})
[IO.File]::WriteAllText((Join-Path $output 'publication.json'), (@{schema=1;privateTest=$true;files=$entries} | ConvertTo-Json -Depth 4))
Write-Output 'Private publication prepared locally. No network upload occurred. Signature verification remains mandatory in the desktop; this script only checks package binding.'
