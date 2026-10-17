param([string]$PythonPath = '', [string]$ModelPath = '', [string]$CaptureName = '')
# Read-only, non-elevated, explicit allowlist. Never enumerate files, serials,
# accounts, registry secrets, browser data, controller events, or recordings.
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
function Known($value) { if ($null -eq $value -or [string]::IsNullOrWhiteSpace([string]$value)) { 'unknown' } else { ([string]$value).Substring(0, [Math]::Min(250, ([string]$value).Length)) } }
$profile = [ordered]@{
    schemaVersion = 1; deviceId = ''; collectedAt = ''
    windowsVersion = 'unknown'; windowsBuild = 'unknown'; architecture = 'unknown'
    cpu = 'unknown'; ramBytes = $null; gpu = 'unknown'; gpuDriver = 'unknown'
    cudaRuntime = 'unknown'; dependencyVersions = 'unknown'; apolloVersion = 'unknown'
    scriptId = 'unknown'; scriptVersion = 'unknown'; modelId = 'unknown'; modelVersion = 'unknown'
    captureDevice = 'unknown'; captureDriver = 'unknown'; captureConfiguration = 'unknown'
    titanFirmware = 'unknown'; titanConnection = 'unknown'; paths = @(); events = @()
}
try { $os = Get-CimInstance Win32_OperatingSystem -Property Version,BuildNumber,OSArchitecture; $profile.windowsVersion = Known $os.Version; $profile.windowsBuild = Known $os.BuildNumber; $profile.architecture = Known $os.OSArchitecture } catch { }
try { $cpu = Get-CimInstance Win32_Processor -Property Name | Select-Object -First 1; $profile.cpu = Known $cpu.Name } catch { }
try { $computer = Get-CimInstance Win32_ComputerSystem -Property TotalPhysicalMemory; $profile.ramBytes = [long]$computer.TotalPhysicalMemory } catch { }
try { $gpus = @(Get-CimInstance Win32_VideoController -Property Name,DriverVersion); $profile.gpu = Known (($gpus | ForEach-Object { $_.Name }) -join '; '); $profile.gpuDriver = Known (($gpus | ForEach-Object { $_.DriverVersion }) -join '; ') } catch { }
if ($PythonPath -and (Test-Path -LiteralPath $PythonPath -PathType Leaf)) {
    try {
        $compiledProfile=Join-Path $PSScriptRoot 'runtime_profile.pyd'
        $embedded=Join-Path (Split-Path -Parent $PSScriptRoot) 'python-runtime/apollo_python.exe'
        if (Test-Path -LiteralPath $embedded -PathType Leaf) {
            $versions=(& $embedded -I --apollo-module support/runtime_profile.py 2>$null) | ConvertFrom-Json
        } elseif (Test-Path -LiteralPath $compiledProfile -PathType Leaf) {
            $versions=(& $PythonPath -I -c 'import sys; sys.path.insert(0,sys.argv[1]); import runtime_profile; runtime_profile.main()' $PSScriptRoot 2>$null) | ConvertFrom-Json
        } else { $versions = (& $PythonPath -I (Join-Path $PSScriptRoot 'runtime-profile.py') 2>$null) | ConvertFrom-Json }
        $profile.dependencyVersions = ($versions | ConvertTo-Json -Compress)
        $profile.cudaRuntime = Known $versions.'nvidia-cuda-runtime-cu12'
    } catch { }
}
if ($ModelPath -and (Test-Path -LiteralPath $ModelPath -PathType Leaf)) {
    try {
        $model = Get-Item -LiteralPath $ModelPath
        # Hash the small selected model manifest only; never read weights/datasets.
        if ($model.Extension -eq '.json' -and $model.Length -le 262144) {
            $profile.modelId = Known $model.Name
            $profile.modelVersion = (Get-FileHash -LiteralPath $ModelPath -Algorithm SHA256).Hash.ToLowerInvariant()
        }
    } catch { }
}
if ($CaptureName) {
    $profile.captureDevice = Known $CaptureName
    try { $driver = Get-CimInstance Win32_PnPSignedDriver -Property DeviceName,DriverVersion | Where-Object DeviceName -eq $CaptureName | Select-Object -First 1; $profile.captureDriver = Known $driver.DriverVersion } catch { }
}
$profile | ConvertTo-Json -Depth 4 -Compress
