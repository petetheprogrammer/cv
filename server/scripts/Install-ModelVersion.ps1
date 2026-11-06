# Stage public metadata and encrypted weights only; never activates an assignment.
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$PreparedVersion,
      [Parameter(Mandatory=$true)][string]$ArtifactRoot)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
# A PowerShell 7 parent can pass its PSModulePath to Windows PowerShell through
# Python. Load this engine's own inbox modules instead of depending on autoload
# resolving the parent's incompatible module inventory. Do not change global
# module paths or relax any hash, path or immutable-version checks.
foreach($module in @('Microsoft.PowerShell.Management','Microsoft.PowerShell.Utility')){
    Import-Module (Join-Path $PSHOME "Modules/$module/$module.psd1") -ErrorAction Stop
}
function Assert-Ordinary([string]$Path){
    if(![IO.Path]::IsPathRooted($Path)){throw 'Model paths must be absolute.'}
    for($part=[IO.Path]::GetFullPath($Path);$part;$part=Split-Path -Parent $part){
        if((Test-Path -LiteralPath $part) -and ((Get-Item -LiteralPath $part -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Redirected model paths are forbidden.'}
    }
}
function Test-Name([string]$Value){return $Value.Length -le 100 -and $Value -cmatch '^[a-z0-9][a-z0-9._-]*$' -and !$Value.Contains('..')}
$source=[IO.Path]::GetFullPath($PreparedVersion);$root=[IO.Path]::GetFullPath($ArtifactRoot)
Assert-Ordinary $source;Assert-Ordinary $root
if(!(Test-Path -LiteralPath $root -PathType Container)){throw 'Use the existing backend artifact directory.'}
$bundlePath=Join-Path $source 'bundle.json';Assert-Ordinary $bundlePath
if((Get-Item -LiteralPath $bundlePath).Length -gt 32768){throw 'Model inventory is too large.'}
$bundle=Get-Content -LiteralPath $bundlePath -Raw | ConvertFrom-Json
if($bundle.schema -ne 1 -or !(Test-Name $bundle.id) -or $bundle.product -cnotin @('auto-swing','aim-engine','auto-green') -or $bundle.files.Count -lt 2 -or $bundle.files.Count -gt 16){throw 'Invalid model inventory.'}
$names=@('bundle.json');$total=0L
foreach($file in $bundle.files){
    if(!(Test-Name $file.name) -or $file.name -cnotmatch '\.(json|ennx)$' -or $names -contains $file.name -or $file.sha256 -cnotmatch '^[a-f0-9]{64}$' -or $file.bytes -le 0 -or $file.bytes -gt 268435456){throw 'Invalid model file.'}
    $path=Join-Path $source $file.name;Assert-Ordinary $path
    if((Get-Item -LiteralPath $path).Length -ne $file.bytes -or (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -cne $file.sha256){throw 'Prepared model bytes do not match the approved inventory.'}
    $names+=$file.name;$total+=$file.bytes
}
if($total -gt 536870912 -or $names -cnotcontains $bundle.manifest -or $names -cnotcontains $bundle.container){throw 'Invalid model inventory size or identity.'}
$versions=[IO.Path]::GetFullPath((Join-Path $root 'model-delivery\versions'))
$destination=[IO.Path]::GetFullPath((Join-Path $versions $bundle.id));Assert-Ordinary $destination
if(!$destination.StartsWith($versions+'\',[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $destination)){throw 'Model versions are immutable; choose a new version ID.'}
$null=New-Item -ItemType Directory -Force -Path $versions
$temporary=Join-Path $versions ('.staging-'+[guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $temporary
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $source $name) -Destination (Join-Path $temporary $name)}
foreach($file in $bundle.files){if((Get-FileHash -LiteralPath (Join-Path $temporary $file.name) -Algorithm SHA256).Hash.ToLowerInvariant() -cne $file.sha256){throw 'Staged model checksum mismatch; inspect the retained staging directory.'}}
Move-Item -LiteralPath $temporary -Destination $destination
[ordered]@{result='staged-not-assigned';id=$bundle.id;product=$bundle.product;directory=$destination;bytes=$total;assignmentChanged=$false;servicesRestarted=$false} | ConvertTo-Json
