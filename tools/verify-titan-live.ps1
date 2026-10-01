# Opt-in legacy Gtuner helper lifecycle check. Not part of CTest; never generates input.
[CmdletBinding()]
param(
    [string]$ApolloPath,
    [string]$ArtifactDirectory
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
if (!$ApolloPath) { $ApolloPath = Join-Path $repoRoot 'dist/Apollo/Apollo.exe' }
if (!$ArtifactDirectory) { $ArtifactDirectory = Join-Path $repoRoot 'artifacts/titan-lifecycle' }
$ApolloPath = [IO.Path]::GetFullPath($ApolloPath)
$ArtifactDirectory = [IO.Path]::GetFullPath($ArtifactDirectory)
if (!(Test-Path -LiteralPath $ApolloPath -PathType Leaf)) { throw "Apollo executable missing: $ApolloPath" }
[void][IO.Directory]::CreateDirectory($ArtifactDirectory)
$settingsDirectory = Join-Path $ArtifactDirectory 'settings'
[void][IO.Directory]::CreateDirectory($settingsDirectory)
$reportPath = Join-Path $ArtifactDirectory 'lifecycle-results.json'
$hardwareReportPath = Join-Path $ArtifactDirectory 'results.json'

Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes

$script:apolloProcess = $null
$script:apolloStartTime = $null
$script:ownedProcesses = @{}
$script:ownedHelpers = @{}
$script:lastOwnershipScan = [DateTime]::MinValue
$script:report = [ordered]@{
    version = 1
    startedUtc = [DateTime]::UtcNow.ToString('o')
    realHardwareOnly = $true
    generatedInput = $false
    controllerWrites = $false
    apolloPath = $ApolloPath
    initialConnected = $false
    ownedGtunerAndWorkerObserved = $false
    disconnectClearedInput = $false
    helpersExitedAfterDisconnect = $false
    reconnected = $false
    liveSamples = @()
    appExited = $false
    helpersExitedAfterAppClose = $false
    forcedAppTermination = $false
    passed = $false
    errors = @()
}

function Save-Report {
    $script:report.finishedUtc = [DateTime]::UtcNow.ToString('o')
    $script:report.ownedHelpers = @($script:ownedHelpers.Values | ForEach-Object {
        [ordered]@{ processId = [int]$_.ProcessId; name = $_.Name; executablePath = $_.ExecutablePath; createdUtc = $_.CreationDate.ToUniversalTime().ToString('o') }
    })
    [IO.File]::WriteAllText($reportPath, ($script:report | ConvertTo-Json -Depth 8), (New-Object Text.UTF8Encoding($false)))
}

function Assert-Check([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}

function Update-OwnedProcesses([switch]$Force) {
    if (!$script:apolloProcess) { return }
    if (!$Force -and ([DateTime]::UtcNow - $script:lastOwnershipScan).TotalMilliseconds -lt 1000) { return }
    $script:lastOwnershipScan = [DateTime]::UtcNow
    $records = @(Get-CimInstance Win32_Process -Filter "Name='Apollo.exe' OR Name='powershell.exe' OR Name='Gtuner.exe' OR Name='Gpython.exe' OR ProcessId=$($script:apolloProcess.Id)")
    $byId = @{}
    foreach ($record in $records) { $byId[[int]$record.ProcessId] = $record }
    $activeOwned = @{}
    foreach ($entry in @($script:ownedProcesses.GetEnumerator())) {
        $current = $byId[$entry.Key]
        if ($current -and $current.CreationDate -eq $entry.Value.CreationDate) { $activeOwned[$entry.Key] = $current }
    }
    $changed = $true
    while ($changed) {
        $changed = $false
        foreach ($record in $records) {
            $processId = [int]$record.ProcessId
            if (!$activeOwned.ContainsKey($processId) -and $activeOwned.ContainsKey([int]$record.ParentProcessId)) {
                $activeOwned[$processId] = $record
                $script:ownedProcesses[$processId] = $record
                if ($record.Name -in @('Gtuner.exe', 'Gpython.exe')) { $script:ownedHelpers[$processId] = $record }
                $changed = $true
            }
        }
    }
}

function Get-LiveOwnedHelpers {
    Update-OwnedProcesses -Force
    $live = @()
    foreach ($entry in @($script:ownedHelpers.GetEnumerator())) {
        $current = Get-CimInstance Win32_Process -Filter "ProcessId=$($entry.Key)"
        if ($current -and $current.CreationDate -eq $entry.Value.CreationDate) { $live += $current }
    }
    return $live
}

function Get-ApolloWindow {
    $script:apolloProcess.Refresh()
    if ($script:apolloProcess.HasExited) { throw 'The scoped Apollo process exited unexpectedly.' }
    if ($script:apolloProcess.MainWindowHandle -eq [IntPtr]::Zero) { return $null }
    $element = [System.Windows.Automation.AutomationElement]::FromHandle($script:apolloProcess.MainWindowHandle)
    if ($element -and $element.Current.ProcessId -eq $script:apolloProcess.Id) { return $element }
    return $null
}

function Find-Control($Window, [string]$ObjectName) {
    if (!$Window) { return $null }
    $cardName = switch -Regex ($ObjectName) {
        '^(connectionStatus|connectButton)$' { 'connectionCard'; break }
        '^(inputStatus|axis[0-5])$' { 'controllerCard'; break }
        default { throw "Unknown Apollo control identity: $ObjectName" }
    }
    $identity = 'QApplication.apolloWindow.workspace.' + $cardName + '.' + $ObjectName
    $condition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty, $identity)
    $element = $Window.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $condition)
    if ($element -and $element.Current.ProcessId -eq $script:apolloProcess.Id) { return $element }
    return $null
}

function Read-Control($Control, [switch]$Axis) {
    if (!$Control) { return '' }
    # Qt exposes the complete axis label/value through its screen-reader Name.
    if ($Axis -and $Control.Current.Name -match '^[^:]+:\s*(.+)$') { return $matches[1].Trim() }
    $pattern = $null
    if ($Control.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$pattern)) {
        if (![string]::IsNullOrWhiteSpace($pattern.Current.Value)) { return $pattern.Current.Value.Trim() }
    }
    $pattern = $null
    if ($Control.TryGetCurrentPattern([System.Windows.Automation.TextPattern]::Pattern, [ref]$pattern)) {
        $value = $pattern.DocumentRange.GetText(-1)
        if (![string]::IsNullOrWhiteSpace($value)) { return $value.Trim() }
    }
    return $Control.Current.Name.Trim()
}

function Read-Axes($Window) {
    $values = @()
    for ($index = 0; $index -lt 6; $index++) { $values += Read-Control (Find-Control $Window "axis$index") -Axis }
    return $values
}

function Wait-Until([scriptblock]$Condition, [int]$Seconds, [string]$Failure) {
    $elapsed = [Diagnostics.Stopwatch]::StartNew()
    do {
        Update-OwnedProcesses
        if (& $Condition) { return }
        Start-Sleep -Milliseconds 1000
    } while ($elapsed.Elapsed.TotalSeconds -lt $Seconds)
    throw $Failure
}

function Test-Connected {
    $window = Get-ApolloWindow
    return ((Read-Control (Find-Control $window 'connectionStatus')) -eq 'Connected' -and
        (Read-Control (Find-Control $window 'inputStatus')) -eq 'Live hardware input')
}

function Invoke-ConnectionButton([string]$ExpectedName) {
    $button = Find-Control (Get-ApolloWindow) 'connectButton'
    Assert-Check ($null -ne $button) 'Apollo connectButton was not exposed through UI Automation.'
    Assert-Check ($button.Current.Name -eq $ExpectedName) "Expected '$ExpectedName', found '$($button.Current.Name)'."
    Assert-Check $button.Current.IsEnabled 'Apollo connection button is disabled.'
    $button.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
}

function Close-ScopedApollo {
    if (!$script:apolloProcess) { return }
    $script:apolloProcess.Refresh()
    if ($script:apolloProcess.HasExited) { return }
    # Only this script's process is closed. No desktop searches or focus changes.
    Assert-Check ($script:apolloProcess.StartTime -eq $script:apolloStartTime) 'Apollo process identity changed before cleanup.'
    [void]$script:apolloProcess.CloseMainWindow()
    if (!$script:apolloProcess.WaitForExit(10000)) { throw 'Apollo did not close within ten seconds.' }
}

try {
    foreach ($path in @($settingsDirectory, $hardwareReportPath)) {
        Assert-Check ($path -notmatch '["\r\n]') 'Paths containing quotes or newlines are unsupported.'
    }
    $arguments = @('--connect', '--gtuner-helper', '--settings-dir', ('"' + $settingsDirectory + '"'), '--hardware-report', ('"' + $hardwareReportPath + '"'))
    $script:apolloProcess = Start-Process -FilePath $ApolloPath -ArgumentList $arguments -WorkingDirectory ([IO.Path]::GetDirectoryName($ApolloPath)) -WindowStyle Normal -PassThru
    $script:apolloStartTime = $script:apolloProcess.StartTime
    $rootRecord = Get-CimInstance Win32_Process -Filter "ProcessId=$($script:apolloProcess.Id)"
    Assert-Check ($null -ne $rootRecord) 'Could not identify the launched Apollo process.'
    $script:ownedProcesses[[int]$rootRecord.ProcessId] = $rootRecord
    $script:report.apolloProcessId = $script:apolloProcess.Id

    # Gtuner's startup also uses UI Automation. Let that complete without
    # querying Apollo's Qt provider; this wait only scans process ownership.
    Wait-Until {
        return (([DateTime]::UtcNow - $script:apolloStartTime.ToUniversalTime()).TotalSeconds -ge 10.5)
    } 12 'The initial host warmup interval did not finish.'
    Wait-Until { Test-Connected } 45 'Apollo did not show Connected with live hardware input within 45 seconds after host warmup.'
    $script:report.initialConnected = $true
    Update-OwnedProcesses -Force
    $ownedNames = @($script:ownedHelpers.Values | ForEach-Object { $_.Name })
    Assert-Check ($ownedNames -contains 'Gtuner.exe' -and $ownedNames -contains 'Gpython.exe') 'The connected session did not expose both owned Gtuner and Gpython descendants.'
    $script:report.ownedGtunerAndWorkerObserved = $true

    # The initial session has passed Apollo's ten-second evidence timer;
    # an old result file must never satisfy this check.
    Wait-Until {
        Assert-Check (Test-Connected) 'The initial hardware stream stopped while waiting for evidence.'
        return ((Test-Path -LiteralPath $hardwareReportPath -PathType Leaf) -and
            (Get-Item -LiteralPath $hardwareReportPath).LastWriteTimeUtc -ge $script:apolloStartTime.ToUniversalTime())
    } 5 'Apollo did not write a new hardware report for this process.'
    $initialHardware = Get-Content -LiteralPath $hardwareReportPath -Raw | ConvertFrom-Json
    $script:report.initialHardwareReport = $initialHardware
    # The ten-second snapshot can precede a slow host startup. The live UI and
    # owned worker above establish readiness within the supported 45s timeout.
    $initialAxes = @(Read-Axes (Get-ApolloWindow))
    foreach ($value in $initialAxes) { Assert-Check ($value -match '^[-+]?[0-9]+(?:\.[0-9]+)?$') 'The connected session did not expose numeric real controller values.' }
    $script:report.initialLiveAxes = $initialAxes

    Invoke-ConnectionButton 'Disconnect'
    Wait-Until {
        $window = Get-ApolloWindow
        $values = @(Read-Axes $window)
        $inputStatus = Read-Control (Find-Control $window 'inputStatus')
        $script:report.lastDisconnectObservation = [ordered]@{
            timestampUtc = [DateTime]::UtcNow.ToString('o')
            inputStatus = $inputStatus
            axes = $values
        }
        $allDashes = $values.Count -eq 6
        foreach ($value in $values) { if ($value -notin @('-', [string][char]0x2014, [string][char]0x2013)) { $allDashes = $false } }
        return ($inputStatus -eq 'No live data' -and $allDashes)
    } 12 'Disconnect did not expose No live data and six unavailable axis values.'
    $script:report.disconnectClearedInput = $true
    Wait-Until { @(Get-LiveOwnedHelpers).Count -eq 0 } 12 'Owned Gtuner/Gpython processes survived Disconnect.'
    $script:report.helpersExitedAfterDisconnect = $true

    Invoke-ConnectionButton 'Connect Titan'
    $reconnectStarted = [DateTime]::UtcNow
    Wait-Until { ([DateTime]::UtcNow - $reconnectStarted).TotalSeconds -ge 10.5 } 12 'The reconnect host warmup interval did not finish.'
    Wait-Until { Test-Connected } 45 'Apollo did not reconnect with real hardware input within 45 seconds after host warmup.'
    $script:report.reconnected = $true
    for ($sample = 0; $sample -lt 3; $sample++) {
        Assert-Check (Test-Connected) 'The real connection disappeared while sampling the UI.'
        $values = @(Read-Axes (Get-ApolloWindow))
        Assert-Check ($values.Count -eq 6) 'Expected six readable live axes.'
        foreach ($value in $values) { Assert-Check ($value -match '^[-+]?[0-9]+(?:\.[0-9]+)?$') "An axis did not expose a numeric hardware reading: '$value'." }
        $script:report.liveSamples += [ordered]@{ timestampUtc = [DateTime]::UtcNow.ToString('o'); axes = $values }
        Start-Sleep -Milliseconds 1000
    }
    Close-ScopedApollo
    $script:report.appExited = $true
    Wait-Until { @(Get-LiveOwnedHelpers).Count -eq 0 } 12 'Owned Gtuner/Gpython processes survived closing Apollo.'
    $script:report.helpersExitedAfterAppClose = $true
    $script:report.passed = $true
} catch {
    $script:report.errors += $_.Exception.Message
    try {
        $failureWindow = Get-ApolloWindow
        $script:report.failureUIState = [ordered]@{
            timestampUtc = [DateTime]::UtcNow.ToString('o')
            connectionStatus = Read-Control (Find-Control $failureWindow 'connectionStatus')
            inputStatus = Read-Control (Find-Control $failureWindow 'inputStatus')
            connectionButton = Read-Control (Find-Control $failureWindow 'connectButton')
            axes = @(Read-Axes $failureWindow)
        }
    } catch {
        $script:report.failureUIReadError = $_.Exception.Message
    }
} finally {
    try {
        Close-ScopedApollo
    } catch {
        $script:report.errors += ('Cleanup: ' + $_.Exception.Message)
        $script:report.passed = $false
        if ($script:apolloProcess -and !$script:apolloProcess.HasExited -and $script:apolloProcess.StartTime -eq $script:apolloStartTime) {
            Stop-Process -Id $script:apolloProcess.Id -Force
            $script:report.forcedAppTermination = $true
        }
    }
    Save-Report
}
Write-Output "Lifecycle evidence: $reportPath"
if (!$script:report.passed) { throw ($script:report.errors -join ' ') }
