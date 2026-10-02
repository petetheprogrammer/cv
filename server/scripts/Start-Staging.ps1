param([Parameter(Mandatory=$true)][string]$Root,
      [Parameter(Mandatory=$true)][string]$ReleaseDirectory)
$ErrorActionPreference='Stop'
$config=Join-Path ([IO.Path]::GetFullPath($Root)) 'apollo-staging.json'
$exe=Join-Path ([IO.Path]::GetFullPath($ReleaseDirectory)) 'Apollo.Server.exe'
if (!(Test-Path -LiteralPath $config) -or !(Test-Path -LiteralPath $exe)) {throw 'Expected protected staging configuration and a published server release.'}
$probe=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,7443)
try {$probe.Start()} finally {$probe.Stop()}
$stamp=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-ffff')
$oldConfig=$env:APOLLO_SERVER_CONFIG
try {
    $env:APOLLO_SERVER_CONFIG=$config
    $process=Start-Process -FilePath $exe -WorkingDirectory $ReleaseDirectory -PassThru -WindowStyle Hidden -RedirectStandardOutput (Join-Path $Root "server-$stamp.stdout.log") -RedirectStandardError (Join-Path $Root "server-$stamp.stderr.log")
    Write-Output "Staging server PID: $($process.Id). Check https://localhost:7443/health/ready using the generated public certificate."
} finally {$env:APOLLO_SERVER_CONFIG=$oldConfig}
