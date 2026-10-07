[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$OutputPath,
    [ValidateRange(1,2)][int]$MaxBuildJobs = 2
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (Test-Path -LiteralPath $OutputPath) { throw 'Publish to a new versioned directory. Never overwrite a running deployment.' }

$dotnet = Join-Path $env:LOCALAPPDATA 'Microsoft\dotnet\dotnet.exe'
$project = Join-Path (Split-Path -Parent $PSScriptRoot) 'Apollo.Server\Apollo.Server.csproj'

if (-not (Test-Path -LiteralPath $dotnet)) {
    throw "The per-user .NET SDK was not found at $dotnet"
}

& $dotnet publish $project --configuration Release --runtime win-x64 --self-contained true `
    --output $OutputPath "-maxcpucount:$MaxBuildJobs" -p:RestoreLockedMode=true -p:DebugType=None
if ($LASTEXITCODE -ne 0) {
    throw "Publishing Apollo Server failed with exit code $LASTEXITCODE"
}

Write-Output "Self-contained server staged at $OutputPath"
Write-Output 'Service registration is intentionally separate and requires an elevated shell plus a dedicated service-account decision.'
