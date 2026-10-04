[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][guid]$TunnelId,
    [Parameter(Mandatory=$true)][string]$CredentialPath,
    [Parameter(Mandatory=$true)][string]$BinaryPath,
    [Parameter(Mandatory=$true)][string]$OperatorSid
)
$ErrorActionPreference = 'Stop'
$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Run this installer from an explicitly approved administrator PowerShell window.'
}
if (Get-Service -Name Cloudflared -ErrorAction SilentlyContinue) { throw 'An existing Cloudflared service must be inspected, not overwritten.' }
$expected = 'f096265ec2fcbe9bb6e2d64268db167ced3fcbb83d894bdb9e2fcdb26f2ea7e2'
if ((Get-FileHash -LiteralPath $BinaryPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expected) { throw 'Official binary checksum mismatch.' }
try {
    $credential = [IO.File]::ReadAllText($CredentialPath) | ConvertFrom-Json
    $validCredential = $credential.TunnelID -eq $TunnelId.ToString() -and
        $credential.AccountTag -match '^[a-f0-9]{32}$' -and
        [Convert]::FromBase64String($credential.TunnelSecret).Length -eq 32
} catch { throw 'Invalid tunnel credential file; contents withheld.' }
if (!$validCredential) { throw 'Credential identity does not match the selected tunnel.' }
$credential = $null
$operator = New-Object Security.Principal.SecurityIdentifier($OperatorSid)
$install = Join-Path $env:ProgramFiles 'SleetVisionTunnel'
$state = Join-Path $env:ProgramData 'SleetVisionTunnel'
foreach ($path in @($install, $state)) {
    if (Test-Path -LiteralPath $path) { throw 'Existing tunnel installation/state directory requires review; refusing to replace it.' }
    $parent = Get-Item -LiteralPath (Split-Path -Parent $path)
    while ($parent) {
        if ($parent.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Refusing a redirected install/state path.' }
        $parent = $parent.Parent
    }
}
foreach ($path in @($install, $state)) {
    New-Item -ItemType Directory -Path $path | Out-Null
    $acl = New-Object Security.AccessControl.DirectorySecurity
    $acl.SetAccessRuleProtection($true, $false)
    foreach ($sid in @('S-1-5-18', 'S-1-5-32-544')) {
        $identity = New-Object Security.Principal.SecurityIdentifier($sid)
        $acl.AddAccessRule((New-Object Security.AccessControl.FileSystemAccessRule($identity, 'FullControl', 'ContainerInherit,ObjectInherit', 'None', 'Allow')))
    }
    foreach ($identity in @($operator, (New-Object Security.Principal.SecurityIdentifier('S-1-5-19')))) {
        $acl.AddAccessRule((New-Object Security.AccessControl.FileSystemAccessRule($identity, 'ReadAndExecute', 'ContainerInherit,ObjectInherit', 'None', 'Allow')))
    }
    Set-Acl -LiteralPath $path -AclObject $acl
}
$binary = Join-Path $install 'cloudflared.exe'
Copy-Item -LiteralPath $BinaryPath -Destination $binary
if ((Get-FileHash -LiteralPath $binary -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expected) { throw 'Installed binary checksum mismatch.' }
$credentials = Join-Path $state 'tunnel-credentials.json'
[IO.File]::WriteAllBytes($credentials, [IO.File]::ReadAllBytes($CredentialPath))
$config = Join-Path $state 'config.yml'
$content = & "$PSScriptRoot/New-TunnelConfig.ps1" -TunnelId $TunnelId -CredentialPath $credentials
[IO.File]::WriteAllText($config, $content, (New-Object Text.UTF8Encoding($false)))
& $binary --config $config tunnel ingress validate
if ($LASTEXITCODE) { throw 'Fail-closed configuration validation failed.' }
# Register with the final ImagePath BEFORE first start. cloudflared's stock
# installer starts immediately, before a local config path can be assigned.
if (![Diagnostics.EventLog]::SourceExists('Cloudflared')) { New-EventLog -LogName Application -Source Cloudflared }
$image = '"' + $binary + '" --config "' + $config + '" tunnel run'
New-Service -Name Cloudflared -BinaryPathName $image -DisplayName 'SleetVision Cloudflare Tunnel' -StartupType Automatic | Out-Null
& sc.exe config Cloudflared start= delayed-auto obj= 'NT AUTHORITY\LocalService' depend= Tcpip/Dnscache
if ($LASTEXITCODE) { throw 'Service startup/account configuration failed; do not start manually until reviewed.' }
& sc.exe failure Cloudflared reset= 86400 actions= restart/10000/restart/30000/restart/60000
if ($LASTEXITCODE) { throw 'Service recovery configuration failed.' }
& sc.exe failureflag Cloudflared 1
if ($LASTEXITCODE) { throw 'Service failure-action flag configuration failed.' }
Start-Service -Name Cloudflared
(Get-Service -Name Cloudflared).WaitForStatus('Running', [TimeSpan]::FromSeconds(30))
Write-Output 'Cloudflared is running as LocalService, automatic delayed start, with restart recovery. No public route or origin was configured.'
