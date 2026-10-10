[CmdletBinding()]
param([string]$Root,[string]$PostgresRoot,[string]$Candidate)
. "$PSScriptRoot/Maintenance.Common.ps1"
if ($env:APOLLO_TEST_DATABASE_IS_DISPOSABLE -cne 'true') {throw 'Disposable test environment required.'}
$Root=Assert-LocalDeploymentPath $Root
$config=Get-Content -LiteralPath (Join-Path $Root 'apollo-staging.json') -Raw | ConvertFrom-Json
$connection=[System.Data.Common.DbConnectionStringBuilder]::new()
$connection.set_ConnectionString($config.ConnectionStrings.Apollo)
if ($connection.get_Item('Host') -notin @('127.0.0.1','localhost') -or $connection.get_Item('Database') -notmatch '^apollo_test_[a-f0-9]{32}$') {throw 'Only test fixture databases are allowed.'}
$backup=Join-Path $Root 'backup';$agent=Join-Path $Root 'agent'
$null=New-Item -ItemType Directory -Path $backup,$agent
$context=@{root=$Root;postgres=$PostgresRoot}
$settings=@{publisherSpki='';auditOwnerId=[guid]::Empty.ToString()}
$operation=@{commit=('a'*40);approvalRun='123';allowAdditiveSchema=$false;packages=@()}
Prepare-HostMaintenance $context $Candidate $backup $settings $operation $agent
Apply-HostMaintenance $context $Candidate $backup $agent $operation
Write-Output 'Real isolated PostgreSQL backup, restore fingerprints, rehearsal, repeat and apply passed.'
