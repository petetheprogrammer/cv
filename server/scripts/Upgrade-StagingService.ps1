[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [Parameter(Mandatory=$true)][string]$CandidateDirectory,
    [Parameter(Mandatory=$true)][string]$VerifiedBackup,
    [string]$PostgresRoot="$env:LOCALAPPDATA\ApolloServer\PostgreSQL\17.11\pgsql",
    [switch]$CheckOnly
)
# This is a local operator action, not a CI/production deployment endpoint.
$ErrorActionPreference='Stop'
$stage='preflight'; $stopped=$false; $switched=$false
$priorConfig=$env:APOLLO_SERVER_CONFIG; $priorPassword=$env:PGPASSWORD
$priorEmail=$env:Bootstrap__OwnerEmail; $priorOwnerPassword=$env:Bootstrap__OwnerPassword
function ExistingPath([string]$Path) {
    if(![IO.Path]::IsPathRooted($Path) -or $Path.StartsWith('\\')){throw 'Absolute local path required.'}
    $full=[IO.Path]::GetFullPath($Path).TrimEnd('\')
    for($part=$full;$part;$part=Split-Path -Parent $part){
        if(!(Test-Path -LiteralPath $part) -or ((Get-Item -LiteralPath $part -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Missing or redirected path.'}
    }
    return $full
}
function Health {
    foreach($endpoint in @('live','ready')){
        $expected=if($endpoint -eq 'live'){'{"status":"ok"}'}else{'{"status":"ready"}'}
        $response=& curl.exe --silent --fail --max-time 3 --cacert (Join-Path $Root 'https-public.pem') "https://localhost:7443/health/$endpoint"
        if($LASTEXITCODE -ne 0 -or $response -ne $expected){return $false}
    }
    return $true
}
function WaitHealthy {
    for($attempt=0;$attempt -lt 40;$attempt++){
        if(Health){return};Start-Sleep -Milliseconds 500
    }
    throw 'Staging health check failed.'
}
function DatabaseRows {
    # Only hashes/counts are returned; row contents never leave protected storage.
    $args=@('-h','127.0.0.1','-p','15432','-U',$connection.get_Item('username'),'-d','apollo_staging','-w','-X','-t','-A','-v','ON_ERROR_STOP=1')
    $tables="SELECT tablename FROM pg_tables WHERE schemaname='public' ORDER BY tablename" | & "$PostgresRoot\bin\psql.exe" @args
    if($LASTEXITCODE){throw 'Database inventory failed.'}
    $queries=foreach($table in $tables){
        if($table -cnotmatch '^[A-Za-z_][A-Za-z0-9_]*$'){throw 'Unexpected table identifier.'}
        'SELECT '''+$table+''', count(*), md5(COALESCE(string_agg(to_jsonb(t)::text, chr(10) ORDER BY to_jsonb(t)::text), '''')) FROM "'+$table+'" t;'
    }
    $rows=($queries -join "`n") | & "$PostgresRoot\bin\psql.exe" @args
    if($LASTEXITCODE){throw 'Database snapshot failed.'}
    return ($rows -join "`n")
}
try {
    if(@(Get-ChildItem Env: | Where-Object Name -match '^(ConnectionStrings|Security|Storage|Kestrel|Discord|Bootstrap)__').Count){throw 'Clear application configuration overrides before upgrade.'}
    $Root=ExistingPath $Root; $CandidateDirectory=ExistingPath $CandidateDirectory
    $VerifiedBackup=ExistingPath $VerifiedBackup; $PostgresRoot=ExistingPath $PostgresRoot
    if(!$CandidateDirectory.StartsWith($Root+'\releases\',[StringComparison]::OrdinalIgnoreCase) -or !$VerifiedBackup.StartsWith($Root+'\backups\',[StringComparison]::OrdinalIgnoreCase)){throw 'Paths must remain inside this staging deployment.'}
    $candidate=ExistingPath (Join-Path $CandidateDirectory 'Apollo.Server.exe')
    $receipt=Get-Content -LiteralPath (Join-Path $VerifiedBackup 'verification.json') -Raw | ConvertFrom-Json
    if($receipt.restoreVerified -ne $true -or $receipt.candidateMigrationsVerified -ne $true -or $receipt.rollbackReadinessVerified -ne $true -or $receipt.candidate -ine $candidate){throw 'A verified backup for this exact candidate is required.'}
    if($receipt.candidateDllSha256 -ne (Get-FileHash (Join-Path $CandidateDirectory 'Apollo.Server.dll')).Hash -or $receipt.databaseDumpSha256 -ne (Get-FileHash (Join-Path $VerifiedBackup 'database.dump')).Hash){throw 'Verified evidence changed.'}
    & "$PSScriptRoot\Install-StagingServices.ps1" -Root $Root -ReleaseDirectory $CandidateDirectory -PostgresRoot $PostgresRoot -CheckOnly
    if($LASTEXITCODE){throw 'Staging configuration preflight failed.'}
    $stage='validate existing service identity and environment'
    $service=Get-CimInstance Win32_Service -Filter "Name='ApolloLicensingStaging'"
    if($service.PathName -notmatch '^"([^\"]+\\Apollo.Server.exe)"$' -or $Matches[1] -ine $receipt.previous -or $service.StartName -ine 'NT SERVICE\ApolloLicensingStaging'){throw 'Unexpected previous service or identity.'}
    $previous=$receipt.previous
    $serviceEnvironment=@((Get-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Services\ApolloLicensingStaging' -Name Environment).Environment)
    if($serviceEnvironment.Count -ne 1 -or $serviceEnvironment[0] -cne ('APOLLO_SERVER_CONFIG='+ (Join-Path $Root 'apollo-staging.json'))){throw 'Unexpected service configuration overrides.'}
    $stage='verify current HTTPS health'
    if(!(Health)){throw 'The existing deployment must be healthy before upgrade.'}
    $configPath=Join-Path $Root 'apollo-staging.json'
    $config=Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json
    if($config.Bootstrap){throw 'Owner bootstrap must not be configured during an upgrade.'}
    $connection=New-Object System.Data.Common.DbConnectionStringBuilder
    $connection.set_ConnectionString([string]$config.ConnectionStrings.Apollo)
    $env:PGPASSWORD=$connection.get_Item('password')
    $stage='verify source database still matches backup'
    $before=DatabaseRows
    if($before -cne [IO.File]::ReadAllText((Join-Path $VerifiedBackup 'before.snapshot'))){throw 'Database changed since the verified backup. Take and verify a fresh backup first.'}
    $stage='verify unchanged configuration and keys'
    $keyHashes=@{}
    foreach($name in @('apollo-staging.json','sign.pfx','encrypt.pfx','https.pfx','lease.pem')){
        $keyHashes[$name]=(Get-FileHash (Join-Path $Root $name)).Hash
        if($keyHashes[$name] -ne (Get-FileHash (Join-Path $VerifiedBackup $name)).Hash){throw 'Configuration/key material changed since backup.'}
    }
    $stage='verify adjacent services'
    $untouched=@{}
    foreach($name in @('ApolloLicensingStagingDb','Cloudflared','SleetVisionUpdateStaging')){
        $item=Get-CimInstance Win32_Service -Filter "Name='$name'"
        if($item.State -ne 'Running'){throw 'An adjacent service is not running.'}
        $untouched[$name]=$item.ProcessId
    }
    if($CheckOnly){Write-Output 'PASS: Candidate, restore/rollback evidence, original rows/keys and live staging service validated. No changes made.';exit 0}
    $principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if(!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator approval required.'}
    $stage='stop only the staging backend'
    Stop-Service ApolloLicensingStaging
    (Get-Service ApolloLicensingStaging).WaitForStatus('Stopped',[TimeSpan]::FromSeconds(30))
    $stopped=$true
    if($before -cne (DatabaseRows)){throw 'Database changed before the maintenance window; retry with a new verified backup.'}
    $stage='apply verified additive migrations'
    $env:APOLLO_SERVER_CONFIG=$configPath
    $env:Bootstrap__OwnerEmail=$null; $env:Bootstrap__OwnerPassword=$null
    & $candidate --initialize *> (Join-Path $VerifiedBackup 'live-migration.log')
    if($LASTEXITCODE){throw 'Migration failed; private log preserved.'}
    $after=DatabaseRows
    foreach($row in ($before -split "`n")){
        if($row -match '^(OpenIddictApplications|__EFMigrationsHistory)\|'){continue}
        if(($after -split "`n") -cnotcontains $row){throw 'An existing data row changed unexpectedly.'}
    }
    foreach($name in $keyHashes.Keys){if($keyHashes[$name] -ne (Get-FileHash (Join-Path $Root $name)).Hash){throw 'Configuration/key preservation check failed.'}}
    $stage='switch the staging backend service'
    $acl=Get-Acl -LiteralPath $CandidateDirectory
    $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new('NT SERVICE\ApolloLicensingStaging','ReadAndExecute','ContainerInherit,ObjectInherit','None','Allow'))
    Set-Acl -LiteralPath $CandidateDirectory -AclObject $acl
    & "$env:SystemRoot\System32\sc.exe" config ApolloLicensingStaging binPath= ('\"'+$candidate+'\"') | Out-Null
    if($LASTEXITCODE){throw 'Service executable update failed.'}
    $switched=$true
    Start-Service ApolloLicensingStaging
    WaitHealthy
    $stage='controlled backend restart'
    Restart-Service ApolloLicensingStaging
    WaitHealthy
    foreach($name in $untouched.Keys){
        $item=Get-CimInstance Win32_Service -Filter "Name='$name'"
        if($item.State -ne 'Running' -or $item.ProcessId -ne $untouched[$name]){throw 'Adjacent service changed; investigate without restarting it.'}
    }
    foreach($port in @(7443,15432)){
        $listeners=@(Get-NetTCPConnection -State Listen -LocalPort $port -ErrorAction Stop)
        if(!$listeners.Count -or @($listeners | Where-Object LocalAddress -ne '127.0.0.1').Count){throw 'Unexpected staging listener.'}
    }
    [IO.File]::WriteAllText((Join-Path $VerifiedBackup 'upgrade.json'),(@{success=$true;restartVerified=$true;keysPreserved=$true;originalRowsPreserved=$true;adjacentServicesUnchanged=$true;loopbackOnly=$true;candidate=$candidate;previous=$previous} | ConvertTo-Json))
    Write-Output 'SUCCESS: Private staging upgraded and restarted; original records/keys preserved; database, Cloudflare and update services unaffected. No public route or customer release.'
} catch {
    Write-Output "FAILED during $stage. Protected evidence retained; no database reset or key replacement was attempted."
    if($stopped){
        try {
            Stop-Service ApolloLicensingStaging -ErrorAction SilentlyContinue
            if($switched){
                & "$env:SystemRoot\System32\sc.exe" config ApolloLicensingStaging binPath= ('\"'+$previous+'\"') | Out-Null
                if($LASTEXITCODE){throw 'Rollback service configuration failed.'}
            }
            Start-Service ApolloLicensingStaging;WaitHealthy
            Write-Output 'Previous backend restored to healthy operation. Additive migrations retained; no destructive migration rollback performed.'
        } catch {Write-Output 'Previous backend recovery requires operator inspection of protected logs. Do not reset the database.'}
    }
    exit 1
} finally {
    $env:APOLLO_SERVER_CONFIG=$priorConfig;$env:PGPASSWORD=$priorPassword
    $env:Bootstrap__OwnerEmail=$priorEmail;$env:Bootstrap__OwnerPassword=$priorOwnerPassword
}
