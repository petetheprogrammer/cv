[CmdletBinding()]
param([string]$PostgresRoot = "$env:LOCALAPPDATA\ApolloServer\PostgreSQL\17.11\pgsql",
      [string]$Dotnet = "$env:LOCALAPPDATA\Microsoft\dotnet\dotnet.exe",
      [string]$Results = '',
      [string]$Filter = '',
      [ValidateRange(1,16)][int]$MaxBuildJobs = 2)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$testProject = Join-Path $repo 'server\Apollo.Server.Tests\Apollo.Server.Tests.csproj'
& $Dotnet build $testProject -c Release "-maxcpucount:$MaxBuildJobs" -p:RestoreLockedMode=true
if ($LASTEXITCODE) { throw 'Test build failed.' }
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $repo 'server\Apollo.Server.Tests\bin\Release\net10.0\playwright.ps1') install chromium --only-shell
if ($LASTEXITCODE) { throw 'Required Chromium test browser installation failed.' }
if (!$Results) { $Results = Join-Path $repo 'artifacts\backend-tests' }
$Results = [IO.Path]::GetFullPath($Results)
$testRoot = Join-Path ([IO.Path]::GetTempPath()) ('apollo-tests-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $testRoot | Out-Null
$data = Join-Path $testRoot 'data'
$passwordPath = Join-Path $testRoot 'init-password'
$password = [guid]::NewGuid().ToString('N') + [guid]::NewGuid().ToString('N')
[IO.File]::WriteAllText($passwordPath, $password)
$listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$listener.Start(); $port = $listener.LocalEndpoint.Port; $listener.Stop()
$prior = $env:APOLLO_TEST_PG_CONNECTION
$started = $false
try {
    & (Join-Path $PostgresRoot 'bin\initdb.exe') -D $data -U postgres --pwfile=$passwordPath --auth=scram-sha-256 --encoding=UTF8 --locale=C
    if ($LASTEXITCODE) { throw 'Isolated PostgreSQL initialization failed.' }
    [IO.File]::Delete($passwordPath)
    & (Join-Path $PostgresRoot 'bin\pg_ctl.exe') -D $data -l (Join-Path $testRoot 'postgres.log') -o "-h 127.0.0.1 -p $port" -w start
    if ($LASTEXITCODE) { throw 'Isolated PostgreSQL startup failed.' }
    $started = $true
    $env:APOLLO_TEST_PG_CONNECTION = "Host=127.0.0.1;Port=$port;Database=postgres;Username=postgres;Password=$password"
    $env:APOLLO_TEST_DATABASE_IS_DISPOSABLE = 'true'
    $env:APOLLO_TEST_REPO = $repo
    $env:APOLLO_TEST_POSTGRES = $PostgresRoot
    $env:APOLLO_TEST_DOTNET = $Dotnet
    $env:APOLLO_TEST_CONTRACT_PATH = Join-Path $Results 'lease-contract.json'
    $selection = @()
    if ($Filter) { $selection = @('--filter', $Filter); Write-Output 'Focused diagnostic run only; full verification remains required.' }
    & $Dotnet test $testProject -c Release --no-build --no-restore "-maxcpucount:$MaxBuildJobs" --logger 'trx;LogFileName=backend.trx' --results-directory $Results @selection
    $testExit = $LASTEXITCODE
    if ($testExit -eq 0 -and !$Filter) {
        foreach ($fixture in @('lease-contract.json', 'menu-contract.json', 'model-contract.json')) {
            if (!(Test-Path -LiteralPath (Join-Path $Results $fixture) -PathType Leaf) -or (Get-Item -LiteralPath (Join-Path $Results $fixture)).Length -eq 0) { throw "Missing contract evidence: $fixture" }
        }
    }
    if ($testExit -eq 0 -and !$Filter) { & (Join-Path $PSScriptRoot 'Test-BackupRestore.ps1') -PostgresBin (Join-Path $PostgresRoot 'bin') }
} finally {
    $env:APOLLO_TEST_PG_CONNECTION = $prior
    $env:APOLLO_TEST_DATABASE_IS_DISPOSABLE = $null
    $env:APOLLO_TEST_REPO = $null
    $env:APOLLO_TEST_POSTGRES = $null
    $env:APOLLO_TEST_DOTNET = $null
    $env:APOLLO_TEST_CONTRACT_PATH = $null
    if ($started) { & (Join-Path $PostgresRoot 'bin\pg_ctl.exe') -D $data -m fast -w stop }
    if (Test-Path -LiteralPath $passwordPath) { [IO.File]::Delete($passwordPath) }
    $password = $null
    Write-Output "Isolated cluster and logs retained for inspection: $testRoot"
}
exit $testExit
