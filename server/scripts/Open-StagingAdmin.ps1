[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [ValidateSet('Open','Start','Restart')][string]$Action='Open',
    [switch]$Elevated
)
$ErrorActionPreference='Stop'
$services=@('ApolloLicensingStagingDb','ApolloLicensingStaging')
try {
    $configPath=Join-Path $Root 'apollo-staging.json'
    if (!(Test-Path -LiteralPath $configPath)) { throw 'Missing existing staging configuration.' }
    $installed=@(Get-Service $services -ErrorAction Stop)
    $needsStart=@($installed | Where-Object {$_.Status -ne 'Running'}).Count -gt 0
    if ($needsStart -or $Action -eq 'Restart') {
        $principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
        if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
            if ($Elevated) { throw 'Administrator approval was not granted.' }
            $next=if ($Action -eq 'Restart') {'Restart'} else {'Start'}
            $arguments='-NoProfile -ExecutionPolicy Bypass -File "'+$PSCommandPath+'" -Root "'+$Root+'" -Action '+$next+' -Elevated'
            $child=Start-Process -FilePath "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -ArgumentList $arguments -Verb RunAs -WindowStyle Hidden -Wait -PassThru
            if ($child.ExitCode -ne 0) { throw 'Services did not become ready.' }
        } else {
            if ($Action -eq 'Restart') {
                Stop-Service $services[1] -ErrorAction Stop
                Stop-Service $services[0] -ErrorAction Stop
            }
            foreach ($service in $services) { Start-Service $service -ErrorAction Stop }
        }
    }
    $ready=$false
    for ($attempt=0; $attempt -lt 30; $attempt++) {
        $response=& curl.exe --silent --fail --max-time 2 --cacert (Join-Path $Root 'https-public.pem') https://localhost:7443/health/ready
        if ($LASTEXITCODE -eq 0 -and $response -eq '{"status":"ready"}') { $ready=$true; break }
        Start-Sleep -Milliseconds 500
    }
    if (!$ready) { throw 'Readiness check failed.' }
    if (!$Elevated) { Start-Process 'https://localhost:7443/owner' }
    Write-Output 'Apollo staging is ready. Closing the browser does not stop the services.'
} catch {
    if (!$Elevated) {
        Add-Type -AssemblyName PresentationFramework
        [System.Windows.MessageBox]::Show('Apollo could not become ready, or administrator approval was cancelled. No accounts or keys were reset. Check the Apollo staging services in Services and the operations guide.','Apollo server') | Out-Null
    }
    exit 1
}
