param([Parameter(Mandatory=$true)][string]$BundleRoot,[string]$BuildDirectory='build')
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
$trust=Get-Content -LiteralPath "$repo/distribution/beta-release.json" -Raw | ConvertFrom-Json
$packages=Get-Content -LiteralPath "$repo/distribution/beta-native-packages.json" -Raw | ConvertFrom-Json
if($packages.schema -ne 1 -or @($packages.packages).Count -ne 3){throw 'Expected exactly three reviewed native packages.'}
$tool=Join-Path $BuildDirectory 'apollo_sign_package.exe'
$destination=Join-Path $BundleRoot 'packages'
$null=New-Item -ItemType Directory -Path $destination -Force
$seen=@{}
foreach($package in $packages.packages){
    if($package.product -cnotin @('auto-swing','auto-green','aim-engine') -or $seen.ContainsKey($package.product)){throw 'Invalid native package product.'}
    $seen[$package.product]=$true
    $bytes=[Convert]::FromBase64String($package.container)
    if($bytes.Length -lt 80 -or $bytes.Length -gt 16384){throw 'Expected a public native descriptor only.'}
    $path=Join-Path $destination ($package.product+'.apkg')
    if(Test-Path -LiteralPath $path){throw 'Never overwrite an installed package.'}
    [IO.File]::WriteAllBytes($path,$bytes)
    & $tool --verify $path --publisher $trust.publisherSpki --product $package.product
    if($LASTEXITCODE){throw 'Native package signature failed.'}
    # A signed descriptor for old engine sources is not compatible with a new build.
    $length=([int]$bytes[6]*16777216)+([int]$bytes[7]*65536)+([int]$bytes[8]*256)+[int]$bytes[9]
    if($length -lt 2 -or $length+74 -ge $bytes.Length){throw 'Invalid native descriptor container.'}
    $descriptor=(& $tool --descriptor --product $package.product) -join "`n"
    if($LASTEXITCODE -or [Text.Encoding]::UTF8.GetString($bytes,74+$length,$bytes.Length-74-$length) -cne $descriptor.TrimEnd("`r","`n")){throw 'Native package must be signed again for these exact engine sources.'}
}
Write-Output 'Three public native packages match the compiled engines. Host registration remains required.'
