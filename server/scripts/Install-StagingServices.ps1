# Run installation elevated; -CheckOnly performs read-only validation without elevation.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [Parameter(Mandatory=$true)][string]$ReleaseDirectory,
    [Parameter(Mandatory=$true)][string]$PostgresRoot,
    [switch]$AdoptRunningProcesses,
    [switch]$CheckOnly
)
$ErrorActionPreference = 'Stop'
$dbService = 'ApolloLicensingStagingDb'
$appService = 'ApolloLicensingStaging'

function Existing-LocalPath([string]$Path) {
    if (![IO.Path]::IsPathRooted($Path) -or $Path.StartsWith('\\')) { throw 'Absolute local paths are required.' }
    $resolved = [IO.Path]::GetFullPath($Path).TrimEnd('\')
    if (!(Test-Path -LiteralPath $resolved)) { throw 'Required existing deployment path is missing.' }
    for ($part=$resolved; $part; $part=Split-Path -Parent $part) {
        if ((Get-Item -LiteralPath $part -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Redirected deployment paths are not supported.' }
    }
    return $resolved
}
function Grant-Path([string]$Path, [string]$Account, [string]$Rights, [bool]$Recursive=$false) {
    $acl=Get-Acl -LiteralPath $Path
    $inherit=if ($Recursive) {'ContainerInherit,ObjectInherit'} else {'None'}
    $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new($Account,$Rights,$inherit,'None','Allow'))
    Set-Acl -LiteralPath $Path -AclObject $acl
}
function Run-Sc([string[]]$Arguments) {
    & "$env:SystemRoot\System32\sc.exe" @Arguments | Out-Null
    if ($LASTEXITCODE) { throw 'Service configuration failed.' }
}
function Assert-Listener([int]$Port, [string]$ExpectedExecutable) {
    $listeners=@(Get-NetTCPConnection -State Listen -LocalPort $Port -ErrorAction SilentlyContinue)
    foreach ($listener in $listeners) {
        $process=Get-Process -Id $listener.OwningProcess -ErrorAction Stop
        if ($listener.LocalAddress -ne '127.0.0.1' -or $process.Path -ine $ExpectedExecutable) { throw 'An unexpected process owns the staging port. Nothing will be stopped.' }
    }
    return $listeners
}

$stage='preflight'
try {
    $Root=Existing-LocalPath $Root
    $ReleaseDirectory=Existing-LocalPath $ReleaseDirectory
    $PostgresRoot=Existing-LocalPath $PostgresRoot
    if (!$ReleaseDirectory.StartsWith($Root+'\releases\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Release must be inside this staging deployment.' }
    $config=Existing-LocalPath (Join-Path $Root 'apollo-staging.json')
    $data=Existing-LocalPath (Join-Path $Root 'pgdata')
    $exe=Existing-LocalPath (Join-Path $ReleaseDirectory 'Apollo.Server.exe')
    $pgctl=Existing-LocalPath (Join-Path $PostgresRoot 'bin\pg_ctl.exe')
    $postgres=Existing-LocalPath (Join-Path $PostgresRoot 'bin\postgres.exe')
    $null=Existing-LocalPath (Join-Path $ReleaseDirectory 'Microsoft.Extensions.Hosting.WindowsServices.dll')
    if ((Get-Content -LiteralPath (Join-Path $data 'PG_VERSION') -Raw).Trim() -ne '17') { throw 'Expected the existing PostgreSQL 17 cluster.' }
    $settings=Get-Content -LiteralPath $config -Raw | ConvertFrom-Json
    $connection=New-Object System.Data.Common.DbConnectionStringBuilder
    $connection.set_ConnectionString([string]$settings.ConnectionStrings.Apollo)
    if ($connection.get_Item('host') -ne '127.0.0.1' -or $connection.get_Item('port') -ne '15432' -or $connection.get_Item('database') -ne 'apollo_staging') { throw 'Expected the existing loopback staging database.' }
    $endpoints=@($settings.Kestrel.Endpoints.PSObject.Properties)
    if ($endpoints.Count -ne 1 -or $endpoints[0].Value.Url -ne 'https://127.0.0.1:7443' -or $settings.Security.Issuer -ne 'https://localhost:7443/') { throw 'Only the loopback staging endpoint is supported.' }
    $readFiles=@($config, (Join-Path $Root 'https-public.pem'), $settings.Security.SigningCertificatePath, $settings.Security.EncryptionCertificatePath, $settings.Security.LeaseKeyPath, $endpoints[0].Value.Certificate.Path)
    foreach ($file in $readFiles) {
        $full=Existing-LocalPath $file
        if (!$full.StartsWith($Root+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Private material must stay within this staging root.' }
    }
    $packages=Existing-LocalPath $settings.Storage.ArtifactRoot
    $cookies=Existing-LocalPath (Join-Path (Split-Path $settings.Security.EncryptionCertificatePath -Parent) 'cookie-keys')
    foreach ($directory in @($packages,$cookies)) {
        if (!$directory.StartsWith($Root+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Writable storage must stay within staging.' }
    }
    $settings=$null; $connection=$null
    if ($CheckOnly) { Write-Output 'PASS: Existing staging paths and loopback configuration validated. No changes made.'; exit 0 }
    $principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Installation requires administrator approval.' }
    if ((Get-Service $appService,$dbService -ErrorAction SilentlyContinue)) { throw 'Existing services must be managed, not overwritten by installation.' }
    $dbListeners=@(Assert-Listener 15432 $postgres)
    $appListeners=@(Assert-Listener 7443 $exe)
    if (($dbListeners.Count -or $appListeners.Count) -and !$AdoptRunningProcesses) { throw 'Adoption of the verified existing processes requires the explicit switch.' }

    $stage='register services'
    & $pgctl register -N $dbService -D $data -S demand -U "NT SERVICE\$dbService" -w -t 60 -o '-h 127.0.0.1 -p 15432' | Out-Null
    if ($LASTEXITCODE) { throw 'Database service registration failed.' }
    Run-Sc @('create',$appService,'binPath=',('\"'+$exe+'\"'),'start=','demand','obj=',"NT SERVICE\$appService",'depend=',$dbService,'DisplayName=','Apollo licensing staging')
    New-ItemProperty -LiteralPath "HKLM:\SYSTEM\CurrentControlSet\Services\$appService" -Name Environment -PropertyType MultiString -Value @("APOLLO_SERVER_CONFIG=$config") | Out-Null

    $stage='grant isolated service permissions'
    # The database cannot read app keys/config, and the app cannot read raw DB files.
    foreach ($service in @($dbService,$appService)) { Grant-Path $Root "NT SERVICE\$service" 'ReadAndExecute' }
    Grant-Path $data "NT SERVICE\$dbService" 'Modify' $true
    Grant-Path $PostgresRoot "NT SERVICE\$dbService" 'ReadAndExecute' $true
    Grant-Path $ReleaseDirectory "NT SERVICE\$appService" 'ReadAndExecute' $true
    foreach ($file in $readFiles) { Grant-Path $file "NT SERVICE\$appService" 'Read' }
    foreach ($directory in @($cookies,$packages)) { Grant-Path $directory "NT SERVICE\$appService" 'Modify' $true }
    foreach ($service in @($dbService,$appService)) {
        Run-Sc @('failure',$service,'reset=','86400','actions=','restart/10000/restart/30000/restart/60000')
        Run-Sc @('failureflag',$service,'1')
    }
    # Recheck exact ownership immediately before touching either running process.
    $stage='adopt verified manual processes'
    $appListeners=@(Assert-Listener 7443 $exe)
    foreach ($processId in @($appListeners | Select-Object -ExpandProperty OwningProcess -Unique)) {
        Stop-Process -Id $processId -ErrorAction Stop
        Wait-Process -Id $processId -Timeout 20 -ErrorAction SilentlyContinue
    }
    $dbListeners=@(Assert-Listener 15432 $postgres)
    if ($dbListeners.Count) {
        & $pgctl -D $data -m fast -w -t 60 stop | Out-Null
        if ($LASTEXITCODE) { throw 'Database did not shut down cleanly. Do not force it.' }
    }
    $stage='start services'
    foreach ($service in @($dbService,$appService)) { Run-Sc @('config',$service,'start=','auto') }
    Start-Service $dbService
    Start-Service $appService
    $stage='verify HTTPS readiness'
    $ready=$false
    for ($attempt=0; $attempt -lt 30; $attempt++) {
        $response=& curl.exe --silent --fail --max-time 2 --cacert (Join-Path $Root 'https-public.pem') https://localhost:7443/health/ready
        if ($LASTEXITCODE -eq 0 -and $response -eq '{"status":"ready"}') { $ready=$true; break }
        Start-Sleep -Milliseconds 500
    }
    if (!$ready) { throw 'The service has not become ready.' }
    $null=Assert-Listener 15432 $postgres
    $null=Assert-Listener 7443 $exe
    Write-Output 'SUCCESS: Existing staging services are healthy, automatic, and loopback-only. No migrations, account resets, key generation, or public routes.'
} catch {
    # Raw exceptions can contain protected configuration. Emit only a safe stage.
    Write-Output "FAILED during: $stage. Existing data and service registrations are preserved for diagnosis."
    exit 1
}
