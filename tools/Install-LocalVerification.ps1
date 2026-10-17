[CmdletBinding()]
param([string]$Source = '')
$ErrorActionPreference = 'Stop'
if (!$Source) { $Source = Split-Path -Parent $PSScriptRoot }
$repo = (Resolve-Path -LiteralPath $Source).Path
$launcher = Join-Path $repo 'tools\Start-LocalVerification.ps1'
if (!(Test-Path -LiteralPath $launcher -PathType Leaf)) { throw 'Local verification entry point is missing.' }
$shell = New-Object -ComObject WScript.Shell
foreach ($mode in @('Development','Release')) {
$name = if ($mode -eq 'Release') { 'Apollo Release Verification' } else { 'Apollo Local Tests' }
$shortcut = $shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) ($name + '.lnk')))
$shortcut.TargetPath = 'C:\ApolloCI\pwsh\pwsh.exe'
$shortcut.Arguments = '-NoProfile -NoExit -ExecutionPolicy Bypass -File "' + $launcher + '" -Source "' + $repo + '" -Mode ' + $mode
$shortcut.WorkingDirectory = $repo
$shortcut.WindowStyle = 7
$shortcut.IconLocation = (Join-Path $repo 'assets\branding\apollo.ico') + ',0'
$shortcut.Description = $mode + ' checks on committed source; local progress and logs, no GitHub Actions.'
$shortcut.Save()
Write-Output ('Installed ' + $name + ' for ' + $repo)
}
