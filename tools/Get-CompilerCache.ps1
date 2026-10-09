[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$name = 'ccache-4.14.1-windows-x86_64'
$archive = Join-Path $repo ".tools/$name.zip"
$destination = Join-Path $repo '.tools/ccache'
$executable = Join-Path $destination "$name/ccache.exe"
if (!(Test-Path -LiteralPath $archive)) {
    $null = New-Item -ItemType Directory -Force -Path (Split-Path $archive -Parent)
    Invoke-WebRequest -UseBasicParsing -Uri "https://github.com/ccache/ccache/releases/download/v4.14.1/$name.zip" -OutFile $archive
}
if ((Get-FileHash -LiteralPath $archive).Hash -ine '6219f3865ca59aec41ee4b678df171d5d35855ecb2b6dbbbd20690b3a68af7b4') {
    throw 'Pinned official ccache release checksum mismatch; do not extract or execute it.'
}
if (!(Test-Path -LiteralPath $executable)) {
    Expand-Archive -LiteralPath $archive -DestinationPath $destination -Force
}
if ((Get-FileHash -LiteralPath $executable).Hash -ine '0140f2dcce3f795352e37b76b8354f2f3d717d77678370e9fe4e2067f0d58b53') {
    throw 'Extracted compiler cache checksum mismatch; do not execute it.'
}
# Return only the verified executable path, suitable for CMake's launcher.
Write-Output $executable
