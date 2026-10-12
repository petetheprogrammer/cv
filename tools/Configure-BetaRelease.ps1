param([string]$BuildDirectory='build')
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
$config=Get-Content -LiteralPath "$repo/distribution/beta-release.json" -Raw | ConvertFrom-Json
. "$PSScriptRoot/UpdateReleasePolicy.ps1"
$null=Assert-ApolloBetaUpdateConfig ([pscustomobject]@{channel=$config.channel;manifestUrl=$config.manifestUrl;publicSpki=$config.publicSpki;accessTeam='';accessAudience=''})
& cmake --preset windows-local -B $BuildDirectory -DCMAKE_BUILD_TYPE=Release -DAPOLLO_DEVELOPMENT=OFF -DAPOLLO_INTERNAL_TOOLS=OFF `
    "-DCMAKE_CXX_COMPILER_LAUNCHER:STRING=$env:CMAKE_CXX_COMPILER_LAUNCHER" `
    "-DAPOLLO_AUTH_ISSUER=$($config.authIssuer)" "-DAPOLLO_LEASE_SPKI=$($config.leaseSpki)" "-DAPOLLO_PACKAGE_SPKI=$($config.publisherSpki)" `
    "-DAPOLLO_UPDATE_CHANNEL=$($config.channel)" "-DAPOLLO_UPDATE_URL=$($config.manifestUrl)" "-DAPOLLO_UPDATE_SPKI=$($config.publicSpki)" `
    -DAPOLLO_UPDATE_ACCESS_TEAM= -DAPOLLO_UPDATE_ACCESS_AUD=
if($LASTEXITCODE){throw 'Beta release configuration failed.'}
Write-Output 'Configured reviewed public trust settings. No signing key, upload, CI or host change.'
