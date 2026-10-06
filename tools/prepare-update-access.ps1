param()
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$repo = Split-Path -Parent $PSScriptRoot
$root = Join-Path $repo '.deps/cloudflared/2026.9.3'
New-Item -ItemType Directory -Force -Path $root | Out-Null
function Fetch-Pinned([string]$Uri, [string]$Path, [string]$Hash) {
    if (!(Test-Path -LiteralPath $Path) -or (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Hash) {
        Invoke-WebRequest -UseBasicParsing -Uri $Uri -OutFile $Path
    }
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Hash) { throw 'Private-update helper checksum mismatch.' }
}
Fetch-Pinned 'https://github.com/cloudflare/cloudflared/releases/download/2026.9.3/cloudflared-windows-amd64.exe' "$root/cloudflared-access.exe" 'f096265ec2fcbe9bb6e2d64268db167ced3fcbb83d894bdb9e2fcdb26f2ea7e2'
Fetch-Pinned 'https://raw.githubusercontent.com/cloudflare/cloudflared/2026.9.3/LICENSE' "$root/LICENSE" '58d1e17ffe5109a7ae296caafcadfdbe6a7d176f0bc4ab01e12a689b0499d8bd'
Write-Output 'Verified application-local Cloudflare Access helper 2026.9.3. No tunnel/service changes.'
