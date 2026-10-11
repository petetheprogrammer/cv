#Requires -RunAsAdministrator
param(
    [Parameter(Mandatory=$true)][string]$PublicationDirectory,
    [Parameter(Mandatory=$true)][string]$Root,
    [ValidateRange(1024,65535)][int]$Port = 5089,
    [switch]$UnsignedBeta,
    [string]$PublishedApplication
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$serviceName = if ($UnsignedBeta) { 'SleetVisionUpdateBeta' } else { 'SleetVisionUpdateStaging' }
if ($UnsignedBeta -and !$PublishedApplication) { throw 'Beta hosting requires a verified application published on the development PC; no host-side build.' }
$target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Root)
if ($target.StartsWith('\\') -or (Test-Path -LiteralPath $target)) { throw 'Choose a new local update-host directory.' }
for ($ancestor = Split-Path -Parent $target; $ancestor; $ancestor = Split-Path -Parent $ancestor) {
    if ((Test-Path -LiteralPath $ancestor) -and ((Get-Item -LiteralPath $ancestor -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Redirected installation ancestors are forbidden.' }
}
if (Get-Service $serviceName -ErrorAction SilentlyContinue) { throw 'Existing update service must be preserved; use a reviewed upgrade procedure.' }
if (Get-NetTCPConnection -State Listen -LocalPort $Port -ErrorAction SilentlyContinue) { throw 'The selected loopback port is in use.' }
$source = (Resolve-Path -LiteralPath $PublicationDirectory).Path
New-Item -ItemType Directory -Path $target | Out-Null
$acl = New-Object Security.AccessControl.DirectorySecurity
$acl.SetAccessRuleProtection($true,$false)
foreach ($sid in @('S-1-5-18','S-1-5-32-544')) {
    $acl.AddAccessRule((New-Object Security.AccessControl.FileSystemAccessRule((New-Object Security.Principal.SecurityIdentifier($sid)), 'FullControl', 'ContainerInherit,ObjectInherit', 'None', 'Allow')))
}
$acl.AddAccessRule((New-Object Security.AccessControl.FileSystemAccessRule((New-Object Security.Principal.SecurityIdentifier('S-1-5-19')), 'ReadAndExecute', 'ContainerInherit,ObjectInherit', 'None', 'Allow')))
Set-Acl -LiteralPath $target -AclObject $acl
# No credentials, signing keys, database configuration or existing deployment are copied.
if ($PublishedApplication) {
    $appSource = (Resolve-Path -LiteralPath $PublishedApplication).Path
    if (!(Test-Path -LiteralPath "$appSource/Apollo.UpdateHost.exe") -or
        (Get-Item -LiteralPath $appSource).Attributes -band [IO.FileAttributes]::ReparsePoint -or
        (Get-ChildItem -LiteralPath $appSource -Recurse -Force | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint })) { throw 'Expected a real, prepublished update-host directory without links.' }
    New-Item -ItemType Directory -Path "$target/app" | Out-Null
    Get-ChildItem -LiteralPath $appSource -Force | Copy-Item -Destination "$target/app" -Recurse
} else {
    & dotnet publish "$repo/server/Apollo.UpdateHost" -c Release -r win-x64 --self-contained true -maxcpucount:2 -p:RestoreLockedMode=true -p:DebugType=None -o "$target/app"
    if ($LASTEXITCODE) { throw 'Update-host publish failed; nothing started.' }
}
$configPath = Join-Path $target 'update-host.json'
$prior = $env:APOLLO_UPDATE_HOST_CONFIG
try {
    $env:APOLLO_UPDATE_HOST_CONFIG = $configPath
    [IO.File]::WriteAllText($configPath, (@{root=$source;port=$Port;allowUnsignedBeta=$UnsignedBeta.IsPresent} | ConvertTo-Json))
    & "$target/app/Apollo.UpdateHost.exe" --check
    if ($LASTEXITCODE) { throw 'Source publication validation failed; service not installed.' }
    $index = Get-Content -Raw -Encoding UTF8 -LiteralPath "$source/publication.json" | ConvertFrom-Json
    New-Item -ItemType Directory -Path "$target/publication" | Out-Null
    Copy-Item -LiteralPath "$source/publication.json" -Destination "$target/publication"
    foreach ($entry in $index.files) {
        # Repeat filename validation before using data reread from disk as a path.
        if ($entry.file -cnotmatch '^(manifest\.json|ApolloProject\.Apollo-([0-9]+\.[0-9]+\.[0-9]+-(stable|staging|beta)-full\.nupkg|(stable|staging|beta)-Setup\.exe))$') { throw 'Unsafe publication filename.' }
        Copy-Item -LiteralPath (Join-Path $source $entry.file) -Destination "$target/publication"
    }
    [IO.File]::WriteAllText($configPath, (@{root="$target/publication";port=$Port;allowUnsignedBeta=$UnsignedBeta.IsPresent} | ConvertTo-Json))
    & "$target/app/Apollo.UpdateHost.exe" --check
    if ($LASTEXITCODE) { throw 'Publication validation failed; service not installed.' }
} finally { $env:APOLLO_UPDATE_HOST_CONFIG = $prior }
& sc.exe create $serviceName binPath= ('\"' + "$target/app/Apollo.UpdateHost.exe" + '\"') start= auto obj= 'NT AUTHORITY\LocalService' DisplayName= $serviceName
if ($LASTEXITCODE) { throw 'Service creation failed; nothing was started.' }
New-ItemProperty -LiteralPath "HKLM:\SYSTEM\CurrentControlSet\Services\$serviceName" -Name Environment -PropertyType MultiString -Value @("APOLLO_UPDATE_HOST_CONFIG=$configPath") -Force | Out-Null
& sc.exe failure $serviceName reset= 86400 actions= restart/10000/restart/30000/restart/60000
if ($LASTEXITCODE) { throw 'Service recovery configuration failed.' }
& sc.exe failureflag $serviceName 1
if ($LASTEXITCODE) { throw 'Service recovery flag configuration failed.' }
Start-Service $serviceName
# SCM's Running state can precede Kestrel readiness. Retry only this loopback
# probe, with a bounded deadline; never treat service creation alone as success.
$ready = $false
$deadline = [DateTime]::UtcNow.AddSeconds(30)
do {
    try { $ready = (Invoke-WebRequest -UseBasicParsing -Uri "http://127.0.0.1:$Port/health/ready" -TimeoutSec 1).StatusCode -eq 204 } catch {}
    if ($ready) { break }
    if ((Get-Service $serviceName).Status -eq 'Stopped') { break }
    Start-Sleep -Milliseconds 200
} while ([DateTime]::UtcNow -lt $deadline)
if (!$ready) { throw 'Update host did not become ready within 30 seconds. Preserve the installation for diagnosis.' }
Write-Output "$serviceName installed. Loopback only. No tunnel or DNS changes were made."
