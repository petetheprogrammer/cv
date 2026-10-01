$ErrorActionPreference = 'Stop'
$runDirectory = Join-Path $PSScriptRoot ('netx-firewall-test-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $runDirectory | Out-Null
$logPath = Join-Path $runDirectory 'result.jsonl'
$taskName = 'NetX-Firewall-Restore-' + [guid]::NewGuid().ToString('N')
$restoreArmed = $false
function Write-TestResult($entry) {
    $entry | ConvertTo-Json -Compress -Depth 5 | Add-Content -LiteralPath $logPath -Encoding UTF8
}
try {
    $original = @(Get-NetFirewallProfile | Select-Object Name,Enabled)
    Write-TestResult @{ Kind='OriginalProfiles'; Time=(Get-Date -Format o); Profiles=$original }
    # Preflight found all profiles enabled. Do not proceed if that has changed.
    if ($original.Count -ne 3 -or @($original | Where-Object { [string]$_.Enabled -ne 'True' }).Count -ne 0) {
        throw 'Firewall profile settings changed since preflight; no test changes were made.'
    }
    if (Get-Process -Name NetX -ErrorAction SilentlyContinue) { throw 'NetX is already running; test cancelled.' }
    $restoreCommand = '-NoProfile -NonInteractive -Command "Set-NetFirewallProfile -Profile Domain,Private,Public -Enabled True"'
    $action = New-ScheduledTaskAction -Execute 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe' -Argument $restoreCommand
    $triggers = @((New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes(2)), (New-ScheduledTaskTrigger -AtStartup))
    $principal = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
    $settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 1)
    Register-ScheduledTask -TaskName $taskName -Action $action -Trigger $triggers -Principal $principal -Settings $settings | Out-Null
    $restoreArmed = $true
    Write-TestResult @{ Kind='AutomaticRestoreArmed'; TaskName=$taskName; Time=(Get-Date -Format o) }
    Set-NetFirewallProfile -Profile Domain,Private,Public -Enabled False
    $during = @(Get-NetFirewallProfile -PolicyStore ActiveStore | Select-Object Name,Enabled)
    Write-TestResult @{ Kind='ProfilesDuringTest'; Time=(Get-Date -Format o); Profiles=$during }
    if (@($during | Where-Object { [string]$_.Enabled -ne 'False' }).Count -ne 0) { throw 'The firewall did not turn off for all profiles.' }
    & (Join-Path $PSScriptRoot 'netx-launch-trace.ps1')
    Write-TestResult @{ Kind='BeforeRestore'; Time=(Get-Date -Format o); Profiles=@(Get-NetFirewallProfile -PolicyStore ActiveStore | Select-Object Name,Enabled); NetXRunning=[bool](Get-Process -Name NetX -ErrorAction SilentlyContinue) }
} catch {
    Write-TestResult @{ Kind='Error'; Time=(Get-Date -Format o); Message=$_.Exception.Message }
} finally {
    if ($restoreArmed) {
        try {
            Set-NetFirewallProfile -Profile Domain,Private,Public -Enabled True
            $restored = @(Get-NetFirewallProfile -PolicyStore ActiveStore | Select-Object Name,Enabled)
            Write-TestResult @{ Kind='RestoredProfiles'; Time=(Get-Date -Format o); Profiles=$restored }
            if (@($restored | Where-Object { [string]$_.Enabled -ne 'True' }).Count -eq 0) {
                Unregister-ScheduledTask -TaskName $taskName -Confirm:$false
                Write-TestResult @{ Kind='AutomaticRestoreTaskRemoved'; Time=(Get-Date -Format o) }
            }
        } catch {
            Write-TestResult @{ Kind='RestoreError'; Message=$_.Exception.Message; AutomaticRestoreTask=$taskName }
        }
    }
}
