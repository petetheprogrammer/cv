param([Parameter(Mandatory=$true)][string]$Configuration,
      [Parameter(Mandatory=$true)][ValidateSet('0','1')][string]$OwnerDevelopment)
$ErrorActionPreference='Stop'
$repo=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$destination=[IO.Path]::GetFullPath((Join-Path $repo 'build/scripts/cv'))
$archiveRoot=[IO.Path]::GetFullPath((Join-Path $repo 'artifacts/previous-script-bundles'))
$archive=[IO.Path]::GetFullPath((Join-Path $archiveRoot ([guid]::NewGuid().ToString('N'))))
if ($destination -ne [IO.Path]::GetFullPath("$repo/build/scripts/cv") -or !$archive.StartsWith($archiveRoot+[IO.Path]::DirectorySeparatorChar)) {throw 'Unsafe generated script directory.'}
if (Test-Path -LiteralPath $destination) {
    if ((Get-Item -LiteralPath $destination).Attributes -band [IO.FileAttributes]::ReparsePoint) {throw 'Generated script directory must not be redirected.'}
    New-Item -ItemType Directory -Force -Path $archiveRoot | Out-Null
    Move-Item -LiteralPath $destination -Destination $archive
}
New-Item -ItemType Directory -Force -Path $destination | Out-Null
if ($Configuration -eq 'Debug' -and $OwnerDevelopment -eq '1') {
    Get-ChildItem -LiteralPath "$repo/scripts/cv" -Filter *.py -File | Copy-Item -Destination $destination
} else {
    foreach ($name in @('minecraft_fishing.py','frame_diagnostic.py','rectangle_detection.py','detection_recording.py')) {
        Copy-Item -LiteralPath "$repo/scripts/cv/$name" -Destination $destination
    }
    foreach ($name in @('mlb_auto_swing.py','aim_engine.py','green_meter.py')) {
        Copy-Item -LiteralPath "$repo/distribution/customer-scripts/$name" -Destination $destination
    }
}
