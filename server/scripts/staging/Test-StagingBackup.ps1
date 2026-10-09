[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Root,
      [Parameter(Mandatory=$true)][string]$ReleaseDirectory,
      [Parameter(Mandatory=$true)][string]$PostgresRoot,
      [Parameter(Mandatory=$true)][string]$RecoveryDirectory)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/Staging.Common.ps1"
$plan=Get-StagingPlan $Root $ReleaseDirectory
$pg=Join-Path (Assert-StagingPath $PostgresRoot) 'bin'
$recovery=Assert-StagingPath $RecoveryDirectory
if ($recovery.StartsWith($plan.Root+'\',[StringComparison]::OrdinalIgnoreCase) -or $recovery -eq $plan.Root) { throw 'Keep recovery evidence outside the live deployment.' }
$acl=Get-Acl -LiteralPath $recovery
$operator=[Security.Principal.WindowsIdentity]::GetCurrent().User.Value
foreach($entry in $acl.Access){
    if($entry.AccessControlType -eq 'Allow' -and $entry.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value -notin @($operator,'S-1-5-18','S-1-5-32-544')){throw 'Recovery directory permits unrelated access; protect it before copying customer data.'}
}
$config=[IO.File]::ReadAllText($plan.Config) | ConvertFrom-Json
$cs=New-Object System.Data.Common.DbConnectionStringBuilder
$cs.set_ConnectionString([string]$config.ConnectionStrings.Apollo)
$sourcePassword=[string]$cs.get_Item('Password')
$test=Join-Path $recovery ('restore-check-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $test | Out-Null
$dump=Join-Path $test 'staging.dump'
$snapshot=@(Get-StagingRows $pg $plan.Port $plan.Database $plan.Role $sourcePassword)
$sourceOptions="--host=127.0.0.1 --port=$($plan.Port) --username=$($plan.Role) --dbname=$($plan.Database) --no-password"
[void](Invoke-StagingProcess (Join-Path $pg 'pg_dump.exe') ($sourceOptions+' --format=custom --file="'+$dump+'"') '' @{PGPASSWORD=$sourcePassword;PGCONNECT_TIMEOUT='10'} 120)
$testData=Join-Path $test 'pgdata'
$testPassword=[guid]::NewGuid().ToString('N')+[guid]::NewGuid().ToString('N')
$pwfile=Join-Path $test 'init-password'
$listener=New-Object Net.Sockets.TcpListener([Net.IPAddress]::Loopback,0)
$listener.Start(); $port=$listener.LocalEndpoint.Port; $listener.Stop()
if($port -in @(5432,$plan.Port)){throw 'Disposable restore port collides with a deployment.'}
$started=$false
try {
    [IO.File]::WriteAllText($pwfile,$testPassword)
    [void](Invoke-StagingProcess (Join-Path $pg 'initdb.exe') ('-D "'+$testData+'" -U postgres --pwfile="'+$pwfile+'" --auth=scram-sha-256 --encoding=UTF8 --locale=C') '' @{} 120)
    [IO.File]::Delete($pwfile)
    [void](Invoke-StagingProcess (Join-Path $pg 'pg_ctl.exe') ('-D "'+$testData+'" -l "'+(Join-Path $test 'postgres.log')+'" -o "-h 127.0.0.1 -p '+$port+'" -w -t 60 start') '' @{} 75 -DiscardOutput)
    $started=$true
    $envs=@{PGPASSWORD=$testPassword;PGCONNECT_TIMEOUT='10'}
    $options="--host=127.0.0.1 --port=$port --username=postgres --no-password"
    [void](Invoke-StagingProcess (Join-Path $pg 'createdb.exe') ($options+' restored_staging') '' $envs)
    [void](Invoke-StagingProcess (Join-Path $pg 'pg_restore.exe') ($options+' --dbname=restored_staging --exit-on-error --no-owner --no-privileges "'+$dump+'"') '' $envs 120)
    $restored=@(Get-StagingRows $pg $port 'restored_staging' 'postgres' $testPassword)
    Assert-StagingRowsEqual $snapshot $restored
    $after=@(Get-StagingRows $pg $plan.Port $plan.Database $plan.Role $sourcePassword)
    Assert-StagingRowsEqual $snapshot $after
    $result=@{passed=$true;tables=$snapshot.Count;rows=($snapshot | Measure-Object Rows -Sum).Sum;dumpSha256=(Get-FileHash -LiteralPath $dump -Algorithm SHA256).Hash;sourceUnchanged=$true;tablesEvidence=$snapshot}
    [IO.File]::WriteAllText((Join-Path $test 'restore-result.json'),($result | ConvertTo-Json -Depth 8))
    Write-Output "PASS: actual staging backup restored to a separate temporary loopback cluster; $($result.tables) public tables and $($result.rows) rows match, including migrations. Source data unchanged. Private dump/evidence retained under the protected recovery directory."
} finally {
    if($started){[void](Invoke-StagingProcess (Join-Path $pg 'pg_ctl.exe') ('-D "'+$testData+'" -m fast -w -t 60 stop') '' @{} 75)}
    if(Test-Path -LiteralPath $pwfile){[IO.File]::Delete($pwfile)}
    $sourcePassword=$null; $testPassword=$null; $cs=$null; $config=$null
}
