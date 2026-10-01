$ErrorActionPreference = 'Stop'
$traceDirectory = Join-Path $PSScriptRoot ('netx-trace-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $traceDirectory | Out-Null
$logPath = Join-Path $traceDirectory 'trace.jsonl'
function Write-Trace($entry) {
    $entry | ConvertTo-Json -Compress -Depth 5 | Add-Content -LiteralPath $logPath -Encoding UTF8
}
$sourceStart = 'NetXTraceStart'
$sourceStop = 'NetXTraceStop'
try {
    Write-Trace @{ Kind='Ready'; Time=(Get-Date -Format o) }
    Register-CimIndicationEvent -Namespace root/cimv2 -Query "SELECT * FROM Win32_ProcessStartTrace WHERE ProcessName = 'NetX.exe'" -SourceIdentifier $sourceStart | Out-Null
    Register-CimIndicationEvent -Namespace root/cimv2 -Query "SELECT * FROM Win32_ProcessStopTrace WHERE ProcessName = 'NetX.exe'" -SourceIdentifier $sourceStop | Out-Null
    Add-Type -AssemblyName UIAutomationClient
    Add-Type -AssemblyName UIAutomationTypes
    $helios = Get-Process -Name HeliosApp | Select-Object -First 1
    $processCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ProcessIdProperty,$helios.Id)
    $window = [System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$processCondition)
    $buttonCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::NameProperty,'Launch Net X')
    $button = $window.FindFirst([System.Windows.Automation.TreeScope]::Descendants,$buttonCondition)
    if (-not $button) { throw 'The Launch Net X button was not found in Helios.' }
    Write-Trace @{ Kind='LaunchRequested'; HeliosProcessId=$helios.Id; Time=(Get-Date -Format o) }
    $button.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
    $deadline = (Get-Date).AddSeconds(40)
    $seen = @{}
    $seenConnections = @{}
    $stopSeen = $false
    while ((Get-Date) -lt $deadline) {
        foreach ($evt in @(Get-Event -ErrorAction SilentlyContinue | Where-Object { $_.SourceIdentifier -in $sourceStart,$sourceStop })) {
            $detail = $evt.SourceEventArgs.NewEvent
            $entry = @{ Kind=$evt.SourceIdentifier; Time=$evt.TimeGenerated.ToString('o'); ProcessId=$detail.ProcessID; ParentProcessId=$detail.ParentProcessID }
            if ($evt.SourceIdentifier -eq $sourceStop) { $entry.ExitStatus=$detail.ExitStatus; $stopSeen=$true }
            Write-Trace $entry
            Remove-Event -EventIdentifier $evt.EventIdentifier
        }
        foreach ($netx in @(Get-Process -Name NetX -ErrorAction SilentlyContinue)) {
            if (-not $seen.ContainsKey($netx.Id)) {
                $seen[$netx.Id] = $true
                $info = Get-CimInstance Win32_Process -Filter ('ProcessId = ' + $netx.Id) -ErrorAction SilentlyContinue
                # Record argument names only; never record session credentials or values.
                $argumentNames = @([regex]::Matches([string]$info.CommandLine,'(?<!\w)--[a-zA-Z][a-zA-Z0-9_-]*') | ForEach-Object {$_.Value})
                $modules = @()
                try { $modules = @($netx.Modules | ForEach-Object {$_.ModuleName}) } catch {}
                Write-Trace @{ Kind='ProcessObserved'; ProcessId=$netx.Id; ArgumentNames=$argumentNames; WindowTitle=$netx.MainWindowTitle; Modules=$modules }
            }
            foreach ($connection in @(Get-NetTCPConnection -OwningProcess $netx.Id -ErrorAction SilentlyContinue)) {
                $connectionKey = [string]$netx.Id + '|' + $connection.RemoteAddress + '|' + $connection.RemotePort + '|' + $connection.State
                if (-not $seenConnections.ContainsKey($connectionKey)) {
                    $seenConnections[$connectionKey] = $true
                    Write-Trace @{ Kind='Connection'; ProcessId=$netx.Id; RemoteAddress=$connection.RemoteAddress; RemotePort=$connection.RemotePort; State=[string]$connection.State; Time=(Get-Date -Format o) }
                }
            }
        }
        if ($stopSeen -and -not (Get-Process -Name NetX -ErrorAction SilentlyContinue)) { break }
        Start-Sleep -Milliseconds 75
    }
    Write-Trace @{ Kind='Finished'; Time=(Get-Date -Format o); NetXStillRunning=[bool](Get-Process -Name NetX -ErrorAction SilentlyContinue) }
} catch {
    Write-Trace @{ Kind='Error'; Message=$_.Exception.Message; Time=(Get-Date -Format o) }
} finally {
    Unregister-Event -SourceIdentifier $sourceStart -ErrorAction SilentlyContinue
    Unregister-Event -SourceIdentifier $sourceStop -ErrorAction SilentlyContinue
}
