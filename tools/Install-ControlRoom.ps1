[CmdletBinding()]
param([string]$Python, [switch]$NoLaunch)
$ErrorActionPreference = 'Stop'
if (!$Python) { $Python = (Get-Command python.exe -ErrorAction Stop).Source }
if (!(Test-Path -LiteralPath $Python -PathType Leaf)) { throw 'Python 3.12 or newer is required on PROX.' }
& $Python -c 'import sys; sys.exit(0 if sys.version_info >= (3,12) else 1)'
if ($LASTEXITCODE) { throw 'Python 3.12 or newer is required.' }
$pythonWindowless = Join-Path (Split-Path -Parent $Python) 'pythonw.exe'
if (!(Test-Path -LiteralPath $pythonWindowless -PathType Leaf)) { throw 'The Windows Python installation needs pythonw.exe for a hidden dashboard helper.' }
$repo = Split-Path -Parent $PSScriptRoot
$source = Join-Path $PSScriptRoot 'control-room'
$homeDirectory = Join-Path $env:LOCALAPPDATA 'ApolloProject/ControlRoom'
$null = New-Item -ItemType Directory -Force -Path $homeDirectory
# The runtime record carries only a random local browser session, never a
# GitHub credential. Restrict it and imported host observations to this user.
if ((Get-Item -LiteralPath $homeDirectory).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Use an ordinary local ControlRoom directory.' }
$acl = [IO.Directory]::GetAccessControl($homeDirectory, [Security.AccessControl.AccessControlSections]::Access)
$acl.SetAccessRuleProtection($true, $false)
foreach ($rule in @($acl.GetAccessRules($true, $false, [Security.Principal.SecurityIdentifier]))) { $acl.RemoveAccessRuleSpecific($rule) }
$userSid = [Security.Principal.WindowsIdentity]::GetCurrent().User
foreach ($sid in @($userSid, [Security.Principal.SecurityIdentifier]::new('S-1-5-18'), [Security.Principal.SecurityIdentifier]::new('S-1-5-32-544'))) {
    $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new($sid,'FullControl','ContainerInherit,ObjectInherit','None','Allow'))
}
[IO.Directory]::SetAccessControl($homeDirectory, $acl)
$versionDirectory = Join-Path $homeDirectory ('versions/' + [DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$null = New-Item -ItemType Directory -Path $versionDirectory
foreach ($name in @('server.py','host_operations.py','desktop_operations.py','index.html','app.js','operations.js','desktop.js','local.js','style.css','icon.svg')) {
    Copy-Item -LiteralPath (Join-Path $source $name) -Destination $versionDirectory
}
Copy-Item -LiteralPath (Join-Path $repo 'assets/branding/apollo.ico') -Destination $versionDirectory
$desktop = [Environment]::GetFolderPath('DesktopDirectory')
$shortcutPath = Join-Path $desktop 'Apollo Control Room.lnk'
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($shortcutPath)
$shortcut.TargetPath = $pythonWindowless
$shortcut.Arguments = '"' + (Join-Path $versionDirectory 'server.py') + '" --home "' + $homeDirectory + '"'
$shortcut.WorkingDirectory = $versionDirectory
$shortcut.WindowStyle = 7
$shortcut.IconLocation = (Join-Path $versionDirectory 'apollo.ico') + ',0'
$shortcut.Description = 'Live CI checks, deployment requests and host receipts. No chat session required.'
$shortcut.Save()
if (!$NoLaunch) { Start-Process -FilePath $pythonWindowless -ArgumentList $shortcut.Arguments -WorkingDirectory $versionDirectory -WindowStyle Hidden }
Write-Output "Installed desktop shortcut: $shortcutPath"
Write-Output "Private local files: $homeDirectory"
Write-Output 'Uses existing Git Credential Manager sign-in. No backend or deployment settings were changed.'
