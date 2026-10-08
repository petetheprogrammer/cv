param([Parameter(Mandatory=$true)][string]$BundleRoot)
$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath $BundleRoot -PathType Container)) { throw 'Controller distribution folder is missing.' }
$entries = @(Get-ChildItem -LiteralPath $BundleRoot -Recurse -Force)
if ($entries | Where-Object {
    (!$_.PSIsContainer -and $_.Extension -in @('.gpc','.gph','.gps','.gbc')) -or
    ($_.PSIsContainer -and $_.Name -eq 'gpc')
}) { throw 'Customer bundle contains loose controller files or a stale GPC directory. Use a clean installation.' }
Write-Output 'Controller distribution: no loose sources, includes, listings or bytecode.'
