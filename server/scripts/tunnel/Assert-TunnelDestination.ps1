[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Path)
$ErrorActionPreference = 'Stop'
if ($Path -notmatch '^[a-zA-Z]:[\\/]' -or $Path -match '[\x00-\x1f]') { throw 'A fully qualified local destination is required.' }
if (Test-Path -LiteralPath $Path) { throw 'Existing tunnel installation/state directory requires review; refusing to replace it.' }
# ProgramData is normally Hidden: -Force inspects it, without changing its ACL
# or allowing junctions/reparse points. Every existing ancestor is checked.
$parent = Get-Item -Force -LiteralPath (Split-Path -Parent $Path)
while ($parent) {
    if ($parent -isnot [IO.DirectoryInfo] -or $parent.Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw 'Refusing a non-directory or redirected install/state ancestor.'
    }
    $parent = $parent.Parent
}
