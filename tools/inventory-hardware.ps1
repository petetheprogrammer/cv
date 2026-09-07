[CmdletBinding()]
param(
    [string]$OutputPath = ''
)

$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($OutputPath)) {
    $OutputPath = Join-Path (Split-Path $PSScriptRoot -Parent) 'artifacts/hardware-inventory.json'
}

# Present devnodes and cached driver properties only. No report reads/writes,
# device resets, firmware operations, USB control transfers, or camera streams.
$propertyNames = @(
    'DEVPKEY_Device_Manufacturer', 'DEVPKEY_Device_BusReportedDeviceDesc',
    'DEVPKEY_Device_DriverVersion', 'DEVPKEY_Device_DriverProvider',
    'DEVPKEY_Device_Service', 'DEVPKEY_Device_HardwareIds',
    'DEVPKEY_Device_CompatibleIds'
)
$devices = @(Get-PnpDevice -PresentOnly | Where-Object {
    $_.InstanceId -match '^(USB|HID)\\' -or $_.Class -in @('Camera', 'Monitor')
} | ForEach-Object {
    $device = $_
    $properties = @{}
    Get-PnpDeviceProperty -InstanceId $device.InstanceId -KeyName $propertyNames -ErrorAction SilentlyContinue |
        ForEach-Object { $properties[$_.KeyName] = $_.Data }
    # Retain the bus/device prefix, never the unique instance or serial suffix.
    $prefix = ($device.InstanceId -split '\\')[0..1] -join '\'
    $vendor = $null
    $product = $null
    $interface = $null
    $usagePage = $null
    $usage = $null
    if ($prefix -match 'VID_([0-9A-F]{4})') { $vendor = $Matches[1] }
    if ($prefix -match 'PID_([0-9A-F]{4})') { $product = $Matches[1] }
    if ($prefix -match 'MI_([0-9A-F]{2})') { $interface = $Matches[1] }
    $hardwareIds = @($properties['DEVPKEY_Device_HardwareIds'])
    foreach ($hardwareId in $hardwareIds) {
        if ($hardwareId -match 'UP:([0-9A-F]{4})_U:([0-9A-F]{4})') {
            $usagePage = $Matches[1]
            $usage = $Matches[2]
            break
        }
    }
    [pscustomobject][ordered]@{
        class = $device.Class
        name = $device.FriendlyName
        productName = $properties['DEVPKEY_Device_BusReportedDeviceDesc']
        manufacturerAsReportedByWindows = $properties['DEVPKEY_Device_Manufacturer']
        status = $device.Status
        hardwarePrefix = $prefix
        vendorId = $vendor
        productId = $product
        interfaceNumber = $interface
        hidUsagePage = $usagePage
        hidUsage = $usage
        hardwareIds = $hardwareIds
        compatibleIds = @($properties['DEVPKEY_Device_CompatibleIds'])
        driverProvider = $properties['DEVPKEY_Device_DriverProvider']
        driverVersion = $properties['DEVPKEY_Device_DriverVersion']
        driverService = $properties['DEVPKEY_Device_Service']
        endpoints = $null
        endpointsStatus = 'Not exposed by these cached PnP properties; no USB descriptor request was issued.'
    }
} | Sort-Object class, hardwarePrefix)

Add-Type -AssemblyName System.Windows.Forms
$screens = @([System.Windows.Forms.Screen]::AllScreens | ForEach-Object {
    [pscustomobject]@{
        primary = $_.Primary
        x = $_.Bounds.X
        y = $_.Bounds.Y
        width = $_.Bounds.Width
        height = $_.Bounds.Height
    }
})
$inventory = [pscustomobject][ordered]@{
    schemaVersion = 1
    collectedUtc = (Get-Date).ToUniversalTime().ToString('o')
    source = 'Windows Get-PnpDevice/Get-PnpDeviceProperty present devices and Screen.AllScreens'
    privacy = 'No serial numbers, unique instance suffixes, device paths, EDID serials, audio/video data, or controller input collected.'
    deviceCount = $devices.Count
    displays = $screens
    devices = $devices
}
$parent = Split-Path -Parent ([System.IO.Path]::GetFullPath($OutputPath))
New-Item -ItemType Directory -Path $parent -Force | Out-Null
$inventory | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $OutputPath -Encoding UTF8
Write-Output "Sanitized hardware inventory written: $OutputPath"
Write-Output "Present device records: $($devices.Count); Windows desktop displays: $($screens.Count)"
