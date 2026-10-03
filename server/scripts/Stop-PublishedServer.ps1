[CmdletBinding()]
param(
    [string]$StateRoot = 'D:\ApolloServer'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$executable = Join-Path $StateRoot 'app\staging\Apollo.Server.exe'
$pidPath = Join-Path $StateRoot 'run\apollo-server.pid'

if (-not (Test-Path -LiteralPath $pidPath)) {
    Write-Output 'Apollo Server has no recorded background process.'
    exit 0
}

$processId = [int]([IO.File]::ReadAllText($pidPath).Trim())
$process = Get-Process -Id $processId -ErrorAction SilentlyContinue

if ($process) {
    if ($process.Path -ne $executable) {
        throw "Refusing to stop PID $processId because it is not $executable"
    }

    Stop-Process -Id $processId
    $process.WaitForExit(10000) | Out-Null
    Write-Output "Stopped Apollo Server (PID $processId)."
}

[IO.File]::Delete($pidPath)
