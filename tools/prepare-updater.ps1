param([switch]$PackTool)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$root = Join-Path $repo '.deps/velopack/1.2.161'
New-Item -ItemType Directory -Force -Path $root | Out-Null
function Fetch-Pinned([string]$Name, [string]$Hash, [string]$Archive, [string]$Destination) {
    if (!(Test-Path -LiteralPath $Archive) -or (Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Hash) {
        Invoke-WebRequest -UseBasicParsing -Uri "https://github.com/velopack/velopack/releases/download/1.2.161/$Name" -OutFile $Archive
    }
    if ((Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Hash) { throw "Pinned Velopack hash mismatch: $Name" }
    Expand-Archive -LiteralPath $Archive -DestinationPath $Destination -Force
}
Fetch-Pinned 'velopack_libc_1.2.161.zip' '31de8f2cf05a47bd5328a9f98b0c41aec1582156f6075f1058b26941f7f17c20' "$root/sdk.zip" $root
if ((Get-FileHash -LiteralPath "$root/lib/velopack_libc_win_x64_msvc.dll").Hash.ToLowerInvariant() -ne '3387c5f362501374b2f2d942466c3ec565ac573ec24e3d6e7679c0b8e7828b12') { throw 'Update runtime DLL mismatch' }
if ($PackTool) {
    Fetch-Pinned 'vpk.1.2.161.nupkg' '2b56ce117f803fc70c103cb423bd040e395e40370f6ff6e10818e9ff9c26a323' "$root/vpk.zip" "$root/vpk"
}
Write-Output 'Verified Velopack 1.2.161 is ready.'
