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

$pgCtl = Join-Path $PostgresRoot 'bin\pg_ctl.exe'
$dataRoot = Join-Path $StateRoot 'PostgreSQL\data'
$secretPath = Join-Path $StateRoot 'secrets\apollo-database.dpapi'
$logPath = Join-Path $StateRoot 'logs\postgresql.log'
$dotnet = Join-Path $DotnetRoot 'dotnet.exe'
$project = Join-Path (Split-Path -Parent $PSScriptRoot) 'Apollo.Server\Apollo.Server.csproj'

foreach ($requiredFile in @($pgCtl, $secretPath, $dotnet, $project)) {
    if (-not (Test-Path -LiteralPath $requiredFile)) {
        throw "Run Initialize-LocalServer.ps1 first. Missing: $requiredFile"
    }
}

& $pgCtl -D $dataRoot status *> $null
if ($LASTEXITCODE -ne 0) {
    & $pgCtl -D $dataRoot -l $logPath -w -t 60 start
    if ($LASTEXITCODE -ne 0) {
        throw "PostgreSQL failed to start with exit code $LASTEXITCODE"
    }
}

$securePassword = ConvertTo-SecureString ([IO.File]::ReadAllText($secretPath))
$databasePassword = [Net.NetworkCredential]::new('', $securePassword).Password
$oldConnectionString = $env:ConnectionStrings__Apollo
try {
    $env:ConnectionStrings__Apollo = "Host=127.0.0.1;Port=$DatabasePort;Database=apollo;Username=apollo_backend;Password=$databasePassword;SSL Mode=Disable"
    & $dotnet run --project $project --no-launch-profile
} finally {
    $env:ConnectionStrings__Apollo = $oldConnectionString
    $databasePassword = $null
}
