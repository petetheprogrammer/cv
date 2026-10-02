[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Root,
      [string]$PostgresRoot = "$env:LOCALAPPDATA\ApolloServer\PostgreSQL\17.11\pgsql",
      [string]$Dotnet = "$env:LOCALAPPDATA\Microsoft\dotnet\dotnet.exe")
$ErrorActionPreference = 'Stop'
$repo=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (!( [IO.Path]::IsPathRooted($Root)) -or (Test-Path -LiteralPath $Root)) { throw 'Use a new absolute staging directory. Existing data is never replaced.' }
$probe=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,15432)
try { $probe.Start() } finally { $probe.Stop() }
$adminPassword=[guid]::NewGuid().ToString('N')+[guid]::NewGuid().ToString('N')
$appPassword=[guid]::NewGuid().ToString('N')+[guid]::NewGuid().ToString('N')
$priorConfig=$env:APOLLO_SERVER_CONFIG; $priorPg=$env:PGPASSWORD; $priorStage=$env:APOLLO_STAGING_CONNECTION
try {
    $env:APOLLO_STAGING_CONNECTION="Host=127.0.0.1;Port=15432;Database=apollo_staging;Username=apollo_staging;Password=$appPassword"
    & $Dotnet run --project (Join-Path $repo 'server/Apollo.Server.Setup') -c Release -- $Root
    if($LASTEXITCODE){throw 'Staging configuration generation failed.'}
    # Setup has already restricted this NEW directory to current user and SYSTEM.
    $passwordFile=Join-Path $Root 'init-password'
    [IO.File]::WriteAllText($passwordFile,$adminPassword)
    $data=Join-Path $Root 'pgdata'
    & "$PostgresRoot/bin/initdb.exe" -D $data -U postgres --pwfile=$passwordFile --auth=scram-sha-256 --encoding=UTF8 --locale=C
    if($LASTEXITCODE){throw 'Staging PostgreSQL init failed.'}
    [IO.File]::Delete($passwordFile)
    [IO.File]::WriteAllText((Join-Path $Root 'postgres-admin.dpapi'),(ConvertTo-SecureString $adminPassword -AsPlainText -Force | ConvertFrom-SecureString))
    & "$PostgresRoot/bin/pg_ctl.exe" -D $data -l (Join-Path $Root 'postgres.log') -o '-h 127.0.0.1 -p 15432' -w start
    if($LASTEXITCODE){throw 'Staging PostgreSQL start failed.'}
    $env:PGPASSWORD=$adminPassword
    "CREATE ROLE apollo_staging LOGIN PASSWORD '$appPassword' NOSUPERUSER NOCREATEDB NOCREATEROLE;`nCREATE DATABASE apollo_staging OWNER apollo_staging;" |
        & "$PostgresRoot/bin/psql.exe" -h 127.0.0.1 -p 15432 -U postgres -d postgres --no-psqlrc --set=ON_ERROR_STOP=1
    if($LASTEXITCODE){throw 'Staging role/database creation failed.'}
    $env:APOLLO_SERVER_CONFIG=Join-Path $Root 'apollo-staging.json'
    & $Dotnet run --project (Join-Path $repo 'server/Apollo.Server') -c Release --no-launch-profile -- --initialize
    if($LASTEXITCODE){throw 'Staging migrations/client registration failed.'}
    Write-Output 'Staging database prepared on 127.0.0.1:15432. No production database or certificate trust store was changed.'
    Write-Output 'Set Bootstrap__OwnerEmail and Bootstrap__OwnerPassword securely and run --initialize to provision the owner. See docs/backend-operations.md.'
} finally {
    $env:APOLLO_SERVER_CONFIG=$priorConfig;$env:PGPASSWORD=$priorPg;$env:APOLLO_STAGING_CONNECTION=$priorStage
    $adminPassword=$null;$appPassword=$null
    if($passwordFile -and (Test-Path -LiteralPath $passwordFile)){[IO.File]::Delete($passwordFile)}
}
