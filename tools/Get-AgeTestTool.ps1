[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
$archive=Join-Path $repo '.tools\age-v1.3.2-windows-amd64.zip'
$destination=Join-Path $repo '.tools\age-v1.3.2'
$expected='f48d8f8f9ebe903ab5027ed067652f2cc1db94bc206976430133b905dcd8e8c7'
if(!(Test-Path -LiteralPath $archive)){
    $null=New-Item -ItemType Directory -Force -Path (Split-Path $archive -Parent)
    Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/FiloSottile/age/releases/download/v1.3.2/age-v1.3.2-windows-amd64.zip' -OutFile $archive
}
if((Get-FileHash -LiteralPath $archive).Hash -ine $expected){throw 'Pinned official age release checksum mismatch.'}
if(!(Test-Path -LiteralPath $destination)){Expand-Archive -LiteralPath $archive -DestinationPath $destination}
foreach($item in @(@('age.exe','2821a4ed191da07372acd302e5f6feae7a7985e285e1417765ebe74025af45f0'),@('age-keygen.exe','1549c7049be32695594bedd09bbd352a94b6013a9d5c43364f3c6cd7a09ab61c'))){
    if((Get-FileHash -LiteralPath (Join-Path $destination ('age\'+$item[0]))).Hash -ine $item[1]){throw 'Extracted encryption tool mismatch; do not execute it.'}
}
Write-Output 'Pinned age v1.3.2 tool prepared under ignored .tools (not included in Apollo packages).'
