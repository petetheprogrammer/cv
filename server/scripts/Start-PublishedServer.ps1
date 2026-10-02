[CmdletBinding()]
param(
    [string]$StateRoot = 'D:\ApolloServer',
    [string]$PostgresRoot = "$env:LOCALAPPDATA\ApolloServer\PostgreSQL\17.11\pgsql",
    [ValidateRange(1024, 65535)]
    [int]$DatabasePort = 5432,
    [switch]$Background
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$pgCtl = Join-Path $PostgresRoot 'bin\pg_ctl.exe'
$dataRoot = Join-Path $StateRoot 'PostgreSQL\data'
$secretPath = Join-Path $StateRoot 'secrets\apollo-database.dpapi'
$postgresLog = Join-Path $StateRoot 'logs\postgresql.log'
$executable = Join-Path $StateRoot 'app\staging\Apollo.Server.exe'
$runRoot = Join-Path $StateRoot 'run'
$pidPath = Join-Path $runRoot 'apollo-server.pid'

foreach ($requiredFile in @($pgCtl, $secretPath, $executable)) {
    if (-not (Test-Path -LiteralPath $requiredFile)) {
        throw "Initialize and publish the server first. Missing: $requiredFile"
    }
}

& $pgCtl -D $dataRoot status *> $null
if ($LASTEXITCODE -ne 0) {
    & $pgCtl -D $dataRoot -l $postgresLog -w -t 60 start
    if ($LASTEXITCODE -ne 0) {
        throw "PostgreSQL failed to start with exit code $LASTEXITCODE"
    }
}

$securePassword = ConvertTo-SecureString ([IO.File]::ReadAllText($secretPath))
$databasePassword = [Net.NetworkCredential]::new('', $securePassword).Password
$oldConnectionString = $env:ConnectionStrings__Apollo

try {
    $env:ConnectionStrings__Apollo = "Host=127.0.0.1;Port=$DatabasePort;Database=apollo;Username=apollo_backend;Password=$databasePassword;SSL Mode=Disable"

    if (-not $Background) {
        & $executable
        exit $LASTEXITCODE
    }

    if (Test-Path -LiteralPath $pidPath) {
        $existingId = [int]([IO.File]::ReadAllText($pidPath).Trim())
        $existing = Get-Process -Id $existingId -ErrorAction SilentlyContinue
        if ($existing -and $existing.Path -eq $executable) {
            Write-Output "Apollo Server is already running (PID $existingId)."
            exit 0
        }
    }

    if (Get-NetTCPConnection -State Listen -LocalPort 5078 -ErrorAction SilentlyContinue) {
        throw 'Port 5078 is already in use by another process.'
    }

    New-Item -ItemType Directory -Force -Path $runRoot | Out-Null
    $process = Start-Process -FilePath $executable -WorkingDirectory (Split-Path -Parent $executable) `
        -WindowStyle Hidden -PassThru
    [IO.File]::WriteAllText($pidPath, $process.Id.ToString(), [Text.UTF8Encoding]::new($false))

    $ready = $false
    for ($attempt = 0; $attempt -lt 30; $attempt++) {
        Start-Sleep -Milliseconds 500
        try {
            $response = Invoke-RestMethod -Uri 'http://127.0.0.1:5078/health/ready' -TimeoutSec 2
            if ($response.status -eq 'ready') {
                $ready = $true
                break
            }
        } catch {
            if ($process.HasExited) {
                break
            }
        }
    }

    if (-not $ready) {
        if (-not $process.HasExited) {
            Stop-Process -Id $process.Id -Force
        }
        [IO.File]::Delete($pidPath)
        throw 'Apollo Server did not become ready within 15 seconds.'
    }

    Write-Output "Apollo Server is ready at http://127.0.0.1:5078 (PID $($process.Id))."
} finally {
    $env:ConnectionStrings__Apollo = $oldConnectionString
    $databasePassword = $null
}
