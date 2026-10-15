[CmdletBinding()]
param([string]$Source = '')
$ErrorActionPreference = 'Stop'
if (!$Source) { $Source = Split-Path -Parent $PSScriptRoot }
$repo = (Resolve-Path -LiteralPath $Source).Path
$launcher = Join-Path $repo 'tools\Start-LocalVerification.ps1'
if (!(Test-Path -LiteralPath $launcher -PathType Leaf)) { throw 'Local verification entry point is missing.' }
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) 'Apollo Local Tests.lnk'))
$shortcut.TargetPath = 'C:\ApolloCI\pwsh\pwsh.exe'
$shortcut.Arguments = '-NoProfile -NoExit -ExecutionPolicy Bypass -File "' + $launcher + '" -Source "' + $repo + '"'
$shortcut.WorkingDirectory = $repo
$shortcut.WindowStyle = 7
$shortcut.IconLocation = (Join-Path $repo 'assets\branding\apollo.ico') + ',0'
$shortcut.Description = 'Run all Apollo tests locally; opens progress and retains logs. Tests the committed checkout shown by this shortcut.'
$shortcut.Save()
Write-Output ('Installed Apollo Local Tests for ' + $repo)
