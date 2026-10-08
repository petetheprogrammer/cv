[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [Parameter(Mandatory=$true)][string]$CandidateDirectory,
    [string]$PostgresRoot="$env:LOCALAPPDATA\ApolloServer\PostgreSQL\17.11\pgsql"
)
# Read the existing database; restore/migrate ONLY a fresh isolated cluster.
# Backups contain private account data and remain under the protected staging root.
$ErrorActionPreference='Stop'
$priorPassword=$env:PGPASSWORD; $priorConfig=$env:APOLLO_SERVER_CONFIG
$started=$false; $stage='preflight'
function Pg([string]$Tool,[string[]]$Arguments) {
    # Do not capture pg_ctl through a PowerShell pipeline: its background
    # descendants can inherit the pipe and hold it open after pg_ctl exits.
    # Wait for this exact tool process, not Start-Process -Wait's process tree.
    $log=Join-Path $backup ($Tool+'-'+[guid]::NewGuid().ToString('N'))
    $quoted=($Arguments | ForEach-Object {'"'+($_ -replace '(\\*)"','$1$1\"' -replace '(\\+)$','$1$1')+'"'}) -join ' '
    $operation=Start-Process -FilePath (Join-Path $PostgresRoot "bin\$Tool.exe") -ArgumentList $quoted -WindowStyle Hidden -PassThru -RedirectStandardOutput ($log+'.stdout.log') -RedirectStandardError ($log+'.stderr.log')
    if(!$operation.WaitForExit(60000)){throw 'PostgreSQL operation timed out; inspect the protected logs before retrying.'}
    if($operation.ExitCode){throw 'PostgreSQL operation failed; inspect the protected logs.'}
}
function Snapshot([int]$Port,[string]$User,[string]$Database) {
    $args=@('-h','127.0.0.1','-p',"$Port",'-U',$User,'-d',$Database,'-w','-X','-t','-A','-v','ON_ERROR_STOP=1')
    $tables="SELECT tablename FROM pg_tables WHERE schemaname='public' ORDER BY tablename" | & "$PostgresRoot\bin\psql.exe" @args
    if($LASTEXITCODE){throw 'Snapshot inventory failed.'}
    $queries=foreach($table in $tables){
        if($table -cnotmatch '^[A-Za-z_][A-Za-z0-9_]*$'){throw 'Unexpected table identifier.'}
        'SELECT '''+$table+''', count(*), md5(COALESCE(string_agg(to_jsonb(t)::text, chr(10) ORDER BY to_jsonb(t)::text), '''')) FROM "'+$table+'" t;'
    }
    $result=($queries -join "`n") | & "$PostgresRoot\bin\psql.exe" @args
    if($LASTEXITCODE){throw 'Snapshot failed.'}
    return ($result -join "`n")
}
try {
    if(@(Get-ChildItem Env: | Where-Object Name -match '^(ConnectionStrings|Security|Storage|Kestrel|Discord|Bootstrap|AccountMail|PublicHosting)__').Count){throw 'Clear application configuration overrides before this isolated check.'}
    $Root=[IO.Path]::GetFullPath($Root).TrimEnd('\')
    $candidate=Join-Path ([IO.Path]::GetFullPath($CandidateDirectory)) 'Apollo.Server.exe'
    if(!$Root.StartsWith('D:\') -or !(Test-Path -LiteralPath $candidate)){throw 'Expected an existing local staging root and published candidate.'}
    for($part=$Root;$part;$part=Split-Path -Parent $part){if((Get-Item -LiteralPath $part -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Redirected root rejected.'}}
    $config=Get-Content -LiteralPath (Join-Path $Root 'apollo-staging.json') -Raw | ConvertFrom-Json
    if($config.Bootstrap){throw 'Owner bootstrap must not be configured during a restore verification.'}
    $connection=New-Object System.Data.Common.DbConnectionStringBuilder
    $connection.set_ConnectionString([string]$config.ConnectionStrings.Apollo)
    if($connection.get_Item('host') -ne '127.0.0.1' -or $connection.get_Item('port') -ne '15432' -or $connection.get_Item('database') -ne 'apollo_staging'){throw 'Unexpected source database.'}
    $backup=Join-Path $Root ('backups\'+[guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $backup -Force | Out-Null
    $acl=[Security.AccessControl.DirectorySecurity]::new(); $acl.SetAccessRuleProtection($true,$false)
    foreach($sid in @([Security.Principal.WindowsIdentity]::GetCurrent().User.Value,'S-1-5-18')){
        $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.SecurityIdentifier]::new($sid),'FullControl','ContainerInherit,ObjectInherit','None','Allow'))
    }
    Set-Acl -LiteralPath $backup -AclObject $acl
    $stage='backup existing data'
    foreach($name in @('apollo-staging.json','sign.pfx','encrypt.pfx','https.pfx','lease.pem','https-public.pem','https-public.cer','postgres-admin.dpapi','cookie-keys','packages')){
        Copy-Item -LiteralPath (Join-Path $Root $name) -Destination $backup -Recurse
    }
    $env:PGPASSWORD=$connection.get_Item('password')
    $before=Snapshot 15432 $connection.get_Item('username') 'apollo_staging'
    $null=Pg 'pg_dump' @('-h','127.0.0.1','-p','15432','-U',$connection.get_Item('username'),'-d','apollo_staging','-w','-Fc','-f',(Join-Path $backup 'database.dump'))
    if($before -cne (Snapshot 15432 $connection.get_Item('username') 'apollo_staging')){throw 'Source changed during backup; preserve the dump but retry in a maintenance window.'}
    [IO.File]::WriteAllText((Join-Path $backup 'before.snapshot'),$before)
    $stage='restore isolated cluster'
    $restore=Join-Path $backup 'restore-check'
    New-Item -ItemType Directory -Path $restore | Out-Null
    $testPassword=[guid]::NewGuid().ToString('N')+[guid]::NewGuid().ToString('N')
    $passwordFile=Join-Path $restore 'init-password'
    [IO.File]::WriteAllText($passwordFile,$testPassword)
    $data=Join-Path $restore 'pgdata'
    $null=Pg 'initdb' @('-D',$data,'-U','postgres',"--pwfile=$passwordFile",'--auth=scram-sha-256','--encoding=UTF8','--locale=C')
    [IO.File]::Delete($passwordFile)
    $listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0);$listener.Start();$port=$listener.LocalEndpoint.Port;$listener.Stop()
    if($port -in @(5432,15432)){throw 'Isolated port selection failed.'}
    $null=Pg 'pg_ctl' @('-D',$data,'-l',(Join-Path $restore 'postgres.log'),'-o',"-h 127.0.0.1 -p $port",'-w','start')
    $started=$true; $env:PGPASSWORD=$testPassword
    $common=@('-h','127.0.0.1','-p',"$port",'-U','postgres','-w')
    $null=Pg 'createdb' ($common+@('apollo_restore_check'))
    $null=Pg 'pg_restore' ($common+@('-d','apollo_restore_check','--exit-on-error','--no-owner','--no-privileges',(Join-Path $backup 'database.dump')))
    if($before -cne (Snapshot $port 'postgres' 'apollo_restore_check')){throw 'Restored rows differ from the source snapshot.'}
    $stage='test candidate migrations on restored data'
    $testConnection=New-Object System.Data.Common.DbConnectionStringBuilder
    $testConnection.set_ConnectionString("Host=127.0.0.1;Port=$port;Database=apollo_restore_check;Username=postgres;Password=$testPassword")
    $config.ConnectionStrings.Apollo=$testConnection.ConnectionString
    foreach($property in @('SigningCertificatePath','EncryptionCertificatePath','LeaseKeyPath')){$config.Security.$property=Join-Path $backup ([IO.Path]::GetFileName($config.Security.$property))}
    $config.Storage.ArtifactRoot=Join-Path $backup 'packages'
    if($config.Discord){$config.Discord.Enabled=$false}
    # A restored test instance must never send real email or serve public ingress.
    if($config.PSObject.Properties.Name -contains 'AccountMail'){$config.AccountMail.Enabled=$false}
    if($config.PSObject.Properties.Name -contains 'PublicHosting'){$config.PublicHosting.Enabled=$false}
    $testConfig=Join-Path $restore 'isolated-config.json'
    [IO.File]::WriteAllText($testConfig,($config | ConvertTo-Json -Depth 16))
    $env:APOLLO_SERVER_CONFIG=$testConfig
    & $candidate --initialize *> (Join-Path $restore 'migration.log')
    if($LASTEXITCODE){throw 'Candidate migration failed on the restored database.'}
    $after=Snapshot $port 'postgres' 'apollo_restore_check'
    # Initialization may upsert the public OAuth client; migration history is
    # expected to grow. All other original rows must remain byte-identical.
    foreach($row in ($before -split "`n")){
        if($row -match '^(OpenIddictApplications|__EFMigrationsHistory)\|'){continue}
        if(($after -split "`n") -cnotcontains $row){throw 'Candidate changed existing account/application data unexpectedly.'}
    }
    $stage='verify candidate and rollback binary on migrated copy'
    $service=Get-CimInstance Win32_Service -Filter "Name='ApolloLicensingStaging'"
    if($service.PathName -notmatch '^"([^\"]+\\Apollo.Server.exe)"$'){throw 'Unexpected existing service executable.'}
    $previous=$Matches[1]
    $listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0);$listener.Start();$webPort=$listener.LocalEndpoint.Port;$listener.Stop()
    $endpoint=@($config.Kestrel.Endpoints.PSObject.Properties)[0].Value
    $endpoint.Url="https://127.0.0.1:$webPort"
    $endpoint.Certificate.Path=Join-Path $backup 'https.pfx'
    $config.Security.Issuer="https://localhost:$webPort/"
    [IO.File]::WriteAllText($testConfig,($config | ConvertTo-Json -Depth 16))
    $attempt=0
    foreach($binary in @($candidate,$previous)){
        $attempt++
        $process=Start-Process -FilePath $binary -WorkingDirectory (Split-Path $binary -Parent) -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $restore "web-$attempt.stdout.log") -RedirectStandardError (Join-Path $restore "web-$attempt.stderr.log")
        try {
            $ready=$false
            for($i=0;$i -lt 40;$i++){
                $response=& curl.exe --silent --fail --max-time 2 --cacert (Join-Path $backup 'https-public.pem') "https://localhost:$webPort/health/ready"
                if($LASTEXITCODE -eq 0 -and $response -eq '{"status":"ready"}'){$ready=$true;break}
                if($process.HasExited){break};Start-Sleep -Milliseconds 250
            }
            if(!$ready){throw 'Candidate/rollback binary failed readiness on restored data.'}
        } finally {if(!$process.HasExited){Stop-Process -Id $process.Id; $process.WaitForExit(5000)|Out-Null}}
    }
    [IO.File]::WriteAllText((Join-Path $backup 'verification.json'),(@{restoreVerified=$true;candidateMigrationsVerified=$true;rollbackReadinessVerified=$true;candidate=$candidate;candidateDllSha256=(Get-FileHash (Join-Path $CandidateDirectory 'Apollo.Server.dll')).Hash;previous=$previous;sourceTables=($before -split "`n").Count;databaseDumpSha256=(Get-FileHash (Join-Path $backup 'database.dump')).Hash} | ConvertTo-Json))
    Write-Output "PASS: Full staging backup restored and candidate migration preserved existing rows. Protected backup: $backup"
} catch {
    Write-Output "FAILED during $stage. No source database migration or reset was performed. Private evidence is retained under staging backups."
    exit 1
} finally {
    if($started){& "$PostgresRoot\bin\pg_ctl.exe" -D $data -m fast -w stop | Out-Null}
    if($passwordFile -and (Test-Path -LiteralPath $passwordFile)){[IO.File]::Delete($passwordFile)}
    $env:PGPASSWORD=$priorPassword;$env:APOLLO_SERVER_CONFIG=$priorConfig
    $connection=$null;$config=$null;$testConnection=$null;$testPassword=$null
}
