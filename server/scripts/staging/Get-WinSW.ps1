param([string]$CacheDirectory = "$env:LOCALAPPDATA\ApolloStagingTools")
$ErrorActionPreference='Stop'
$expected='b5066b7bbdfba1293e5d15cda3caaea88fbeab35bd5b38c41c913d492aadfc4f'
if (!(Test-Path -LiteralPath $CacheDirectory)) { New-Item -ItemType Directory -Path $CacheDirectory | Out-Null }
$file=Join-Path $CacheDirectory 'WinSW.NET461-2.12.0.exe'
if (!(Test-Path -LiteralPath $file)) {
    Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/winsw/winsw/releases/download/v2.12.0/WinSW.NET461.exe' -OutFile $file
}
if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expected) { throw 'Pinned official WinSW binary checksum mismatch; refusing execution or replacement.' }
$file
