[CmdletBinding()]
param(
    [string]$StateRoot = 'D:\ApolloServer',
    [string]$PostgresRoot = "$env:LOCALAPPDATA\ApolloServer\PostgreSQL\17.11\pgsql",
    [string]$DotnetRoot = "$env:LOCALAPPDATA\Microsoft\dotnet",
    [ValidateRange(1024, 65535)]
    [int]$DatabasePort = 5432
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function New-ApolloSecret {
    $bytes = New-Object byte[] 36
    $generator = [Security.Cryptography.RandomNumberGenerator]::Create()
    try {
        $generator.GetBytes($bytes)
    } finally {
        $generator.Dispose()
    }

    return [Convert]::ToBase64String($bytes).Replace('+', '-').Replace('/', '_').TrimEnd('=')
}

function Protect-ApolloSecret([string]$Value, [string]$Path) {
    $protected = ConvertTo-SecureString $Value -AsPlainText -Force | ConvertFrom-SecureString
    [IO.File]::WriteAllText($Path, $protected, [Text.UTF8Encoding]::new($false))
}

function Unprotect-ApolloSecret([string]$Path) {
    $secure = ConvertTo-SecureString ([IO.File]::ReadAllText($Path))
    return [Net.NetworkCredential]::new('', $secure).Password
}

$dotnet = Join-Path $DotnetRoot 'dotnet.exe'
$initdb = Join-Path $PostgresRoot 'bin\initdb.exe'
$pgCtl = Join-Path $PostgresRoot 'bin\pg_ctl.exe'
$psql = Join-Path $PostgresRoot 'bin\psql.exe'

foreach ($requiredFile in @($dotnet, $initdb, $pgCtl, $psql)) {
    if (-not (Test-Path -LiteralPath $requiredFile)) {
        throw "Required server tool is missing: $requiredFile"
    }
}

$dataRoot = Join-Path $StateRoot 'PostgreSQL\data'
$logRoot = Join-Path $StateRoot 'logs'
$secretRoot = Join-Path $StateRoot 'secrets'
$artifactRoot = Join-Path $StateRoot 'packages'
$backupRoot = Join-Path $StateRoot 'backups'
$superSecretPath = Join-Path $secretRoot 'postgres-superuser.dpapi'
$appSecretPath = Join-Path $secretRoot 'apollo-database.dpapi'

New-Item -ItemType Directory -Force -Path $dataRoot, $logRoot, $secretRoot, $artifactRoot, $backupRoot | Out-Null
& icacls.exe $secretRoot /inheritance:r /grant:r "$env:USERNAME`:(OI)(CI)F" 'SYSTEM:(OI)(CI)F' | Out-Null

if (-not (Test-Path -LiteralPath (Join-Path $dataRoot 'PG_VERSION'))) {
    $superPassword = New-ApolloSecret
    $passwordFile = [IO.Path]::GetTempFileName()
    try {
        [IO.File]::WriteAllText($passwordFile, $superPassword, [Text.UTF8Encoding]::new($false))
        & $initdb --pgdata=$dataRoot --username=postgres --pwfile=$passwordFile `
            --encoding=UTF8 --locale=C --auth-host=scram-sha-256 --auth-local=scram-sha-256
        if ($LASTEXITCODE -ne 0) {
            throw "initdb failed with exit code $LASTEXITCODE"
        }
        Protect-ApolloSecret $superPassword $superSecretPath
    } finally {
        $superPassword = $null
        if (Test-Path -LiteralPath $passwordFile) {
            [IO.File]::Delete($passwordFile)
        }
    }
}

if (-not (Test-Path -LiteralPath $superSecretPath)) {
    throw "The PostgreSQL superuser secret is missing: $superSecretPath"
}

$postgresConfig = Join-Path $dataRoot 'postgresql.conf'
$configMarker = '# Apollo local server settings'
if (-not (Select-String -LiteralPath $postgresConfig -SimpleMatch $configMarker -Quiet)) {
    $settings = @"

$configMarker
listen_addresses = '127.0.0.1'
port = $DatabasePort
password_encryption = 'scram-sha-256'
ssl = off
"@
    [IO.File]::AppendAllText($postgresConfig, $settings, [Text.UTF8Encoding]::new($false))
}

& $pgCtl -D $dataRoot status *> $null
if ($LASTEXITCODE -ne 0) {
    & $pgCtl -D $dataRoot -l (Join-Path $logRoot 'postgresql.log') -w -t 60 start
    if ($LASTEXITCODE -ne 0) {
        throw "PostgreSQL failed to start with exit code $LASTEXITCODE"
    }
}

$superPassword = Unprotect-ApolloSecret $superSecretPath
$oldPgPassword = $env:PGPASSWORD
try {
    $env:PGPASSWORD = $superPassword
    $roleQuery = & $psql --host=127.0.0.1 --port=$DatabasePort --username=postgres `
        --dbname=postgres --tuples-only --no-align --command="SELECT 1 FROM pg_roles WHERE rolname='apollo_backend';"
    $roleExists = if ($null -eq $roleQuery) { '' } else { $roleQuery.ToString().Trim() }

    if ($roleExists -ne '1') {
        $appPassword = New-ApolloSecret
        $escapedPassword = $appPassword.Replace("'", "''")
        "CREATE ROLE apollo_backend LOGIN PASSWORD '$escapedPassword' NOSUPERUSER NOCREATEDB NOCREATEROLE;" |
            & $psql --host=127.0.0.1 --port=$DatabasePort --username=postgres --dbname=postgres `
                --no-psqlrc --set=ON_ERROR_STOP=1
        if ($LASTEXITCODE -ne 0) {
            throw "Creating the Apollo database role failed with exit code $LASTEXITCODE"
        }
        Protect-ApolloSecret $appPassword $appSecretPath
    } elseif (-not (Test-Path -LiteralPath $appSecretPath)) {
        throw 'The Apollo database role exists, but its protected local secret is missing.'
    }

    $createDatabase = "SELECT 'CREATE DATABASE apollo OWNER apollo_backend' WHERE NOT EXISTS (SELECT FROM pg_database WHERE datname = 'apollo')\gexec"
    $createDatabase | & $psql --host=127.0.0.1 --port=$DatabasePort --username=postgres `
        --dbname=postgres --no-psqlrc --set=ON_ERROR_STOP=1
    if ($LASTEXITCODE -ne 0) {
        throw "Creating the Apollo database failed with exit code $LASTEXITCODE"
    }
} finally {
    $env:PGPASSWORD = $oldPgPassword
    $superPassword = $null
    $appPassword = $null
}

$projectRoot = Split-Path -Parent $PSScriptRoot
$project = Join-Path $projectRoot 'Apollo.Server\Apollo.Server.csproj'
$databasePassword = Unprotect-ApolloSecret $appSecretPath
$oldConnectionString = $env:ConnectionStrings__Apollo
$oldMigrationConnection = $env:APOLLO_MIGRATION_CONNECTION
try {
    $env:ConnectionStrings__Apollo = "Host=127.0.0.1;Port=$DatabasePort;Database=apollo;Username=apollo_backend;Password=$databasePassword;SSL Mode=Disable"
    $env:APOLLO_MIGRATION_CONNECTION = $env:ConnectionStrings__Apollo
    Push-Location $projectRoot
    try {
        & $dotnet tool restore
        if ($LASTEXITCODE -ne 0) { throw 'Restoring .NET tools failed.' }
        & $dotnet restore $project
        if ($LASTEXITCODE -ne 0) { throw 'Restoring server dependencies failed.' }
        & $dotnet build $project --configuration Release --no-restore
        if ($LASTEXITCODE -ne 0) { throw 'Building the server failed.' }
        & $dotnet ef database update --project $project --startup-project $project --configuration Release --no-build
        if ($LASTEXITCODE -ne 0) { throw 'Applying database migrations failed.' }
    } finally {
        Pop-Location
    }
} finally {
    $env:ConnectionStrings__Apollo = $oldConnectionString
    $env:APOLLO_MIGRATION_CONNECTION = $oldMigrationConnection
    $databasePassword = $null
}

$userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
$pathEntries = @($DotnetRoot, (Join-Path $PostgresRoot 'bin'))
foreach ($entry in $pathEntries) {
    if (($userPath -split ';') -notcontains $entry) {
        $userPath = if ([string]::IsNullOrWhiteSpace($userPath)) { $entry } else { "$userPath;$entry" }
    }
}
[Environment]::SetEnvironmentVariable('Path', $userPath, 'User')

Write-Output 'Apollo local database setup is complete.'
Write-Output "Database: 127.0.0.1:$DatabasePort/apollo"
Write-Output "Artifacts: $artifactRoot"
Write-Output 'Credentials: protected with Windows DPAPI for the current account.'
