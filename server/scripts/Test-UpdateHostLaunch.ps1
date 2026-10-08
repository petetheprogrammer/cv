param([string]$OutputDirectory = 'artifacts/update-host-launch')
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw 'Use a new isolated evidence directory.' }
New-Item -ItemType Directory -Path "$out/publication" | Out-Null
[IO.File]::WriteAllText("$out/publication/manifest.json", '{"fixture":true}')
$file = Get-Item -LiteralPath "$out/publication/manifest.json"
$entry = @{file='manifest.json';size=$file.Length;sha256=(Get-FileHash -LiteralPath $file.FullName).Hash.ToLowerInvariant()}
[IO.File]::WriteAllText("$out/publication/publication.json", (@{schema=1;privateTest=$true;files=@($entry)} | ConvertTo-Json -Depth 4))
$listener = New-Object Net.Sockets.TcpListener([Net.IPAddress]::Loopback, 0)
$listener.Start(); $port = $listener.LocalEndpoint.Port; $listener.Stop()
[IO.File]::WriteAllText("$out/host.json", (@{root="$out/publication";port=$port} | ConvertTo-Json))
$prior = $env:APOLLO_UPDATE_HOST_CONFIG
$env:APOLLO_UPDATE_HOST_CONFIG = "$out/host.json"
try {
    foreach ($attempt in 1..2) {
        $proc = Start-Process -FilePath (Get-Command dotnet -CommandType Application).Source -ArgumentList @(('"' + "$repo/server/Apollo.UpdateHost/bin/Release/net10.0/Apollo.UpdateHost.dll" + '"')) -PassThru -WindowStyle Hidden -RedirectStandardOutput "$out/run-$attempt.stdout" -RedirectStandardError "$out/run-$attempt.stderr"
        try {
            $ready = $false
            foreach ($retry in 1..40) {
                if ($proc.HasExited) { throw 'Isolated origin exited unexpectedly.' }
                try { $ready = (Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:$port/health/ready" -TimeoutSec 1).StatusCode -eq 204 } catch {}
                if ($ready) { break }; Start-Sleep -Milliseconds 100
            }
            if (!$ready) { throw 'Isolated origin did not become ready.' }
            $bindings = @(Get-NetTCPConnection -State Listen -OwningProcess $proc.Id)
            if ($bindings.Count -ne 1 -or $bindings[0].LocalAddress -ne '127.0.0.1' -or $bindings[0].LocalPort -ne $port) { throw 'Unexpected listener exposure.' }
            $download = Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:$port/manifest.json"
            if ($download.Content -cne '{"fixture":true}') { throw 'Origin changed the artifact bytes.' }
            foreach ($denied in @('owner','publication.json','credentials.json')) {
                $status = 0
                try { $status = (Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:$port/$denied").StatusCode }
                catch { if ($_.Exception.Response) { $status = [int]$_.Exception.Response.StatusCode } }
                if ($status -ne 404) { throw 'Origin exposed an unapproved route.' }
            }
        } finally { if (!$proc.HasExited) { $proc.Kill(); $proc.WaitForExit() } }
    }
    [IO.File]::WriteAllText("$out/summary.json", (@{passed=$true;loopbackOnly=$true;immutableBytes=$true;backendRoutesAbsent=$true;processRestart=$true;windowsServiceTested=$false;httpsTested=$false} | ConvertTo-Json))
    Write-Output 'Isolated real HTTP origin and controlled process restart passed. Windows service and HTTPS are separate acceptance checks.'
} finally { $env:APOLLO_UPDATE_HOST_CONFIG = $prior }
