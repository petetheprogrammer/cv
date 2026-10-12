param([Parameter(Mandatory=$true)][string]$Request,[string]$Publication)
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
. "$repo/server/scripts/deployment/Desktop.Common.ps1"
$requestValue=Get-Content -LiteralPath $Request -Raw | ConvertFrom-Json
Assert-DesktopRequest $requestValue
if($Publication){
    $config=Get-Content -LiteralPath "$repo/distribution/beta-release.json" -Raw | ConvertFrom-Json
    $null=Assert-DesktopPublication $Publication $config $requestValue
    Write-Output 'Desktop release signature and publication hashes verified.'
}else{
    Write-Output 'Desktop request fields validated. Package signature verification follows after download.'
}
