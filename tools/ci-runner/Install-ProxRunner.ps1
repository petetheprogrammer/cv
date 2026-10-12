param([Parameter(Mandatory=$true)][string]$BundleDirectory,
      [Parameter(Mandatory=$true)][ValidatePattern('^S-1-5-21-[0-9-]+$')][string]$OwnerSid)
$ErrorActionPreference='Stop'
$ciRoot='C:\ApolloCI'
$principal=[Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Creating the dedicated Windows account requires administrator approval.' }
if (Test-Path -LiteralPath $ciRoot) { throw 'ApolloCI already exists; inspect it rather than reinstalling.' }
if (Get-LocalUser -Name ApolloCI -ErrorAction SilentlyContinue) { throw 'ApolloCI account already exists; no account was changed.' }
$bundle=(Resolve-Path -LiteralPath $BundleDirectory).Path
$assets=Get-Content -LiteralPath "$bundle\assets.json" -Raw | ConvertFrom-Json
foreach ($asset in @($assets.runner,$assets.powershell)) {
    if ((Get-FileHash -LiteralPath (Join-Path $bundle $asset.file) -Algorithm SHA256).Hash -ine $asset.sha256) { throw 'Official runner/tool archive hash mismatch.' }
}
$python=Join-Path $bundle 'python-3.12.10-amd64.exe'
$signature=Get-AuthenticodeSignature -LiteralPath $python
if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch '(?:^|, )O=Python Software Foundation(?:,|$)') { throw 'Python installer signature is not valid.' }
# Owner selected a passwordless local console account. Preserve Windows' network
# logon restriction on blank passwords; do not change that machine policy.
if ((Get-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Control\Lsa' -Name LimitBlankPasswordUse).LimitBlankPasswordUse -ne 1) {
    throw 'Windows must already restrict blank-password accounts to local console logon.'
}
$user=New-LocalUser -Name ApolloCI -NoPassword -Description 'Apollo CI; standard local-console account'
Add-LocalGroupMember -SID 'S-1-5-32-545' -Member $user

function Set-PrivateDirectory([string]$Path,[string]$UserSid,[Security.AccessControl.FileSystemRights]$Rights,[string]$ExtraSid='') {
    New-Item -ItemType Directory -Path $Path | Out-Null
    $acl=[Security.AccessControl.DirectorySecurity]::new()
    $acl.SetAccessRuleProtection($true,$false)
    foreach ($entry in @(@('S-1-5-18','FullControl'),@('S-1-5-32-544','FullControl'),@($UserSid,$Rights))) {
        $rule=[Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.SecurityIdentifier]$entry[0],[Security.AccessControl.FileSystemRights]$entry[1],'ContainerInherit,ObjectInherit','None','Allow')
        $acl.AddAccessRule($rule)
    }
    if ($ExtraSid) { $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.SecurityIdentifier]$ExtraSid,'Modify','ContainerInherit,ObjectInherit','None','Allow')) }
    Set-Acl -LiteralPath $Path -AclObject $acl
}
Set-PrivateDirectory $ciRoot $user.SID.Value ReadAndExecute
Set-PrivateDirectory "$ciRoot\bootstrap" $user.SID.Value ReadAndExecute
Set-PrivateDirectory "$ciRoot\downloads" $user.SID.Value ReadAndExecute
foreach ($directory in @('runner','pwsh','python','dotnet','toolcache','cache')) { Set-PrivateDirectory "$ciRoot\$directory" $user.SID.Value Modify }
Set-PrivateDirectory "$ciRoot\registration" $user.SID.Value ReadAndExecute $OwnerSid
Copy-Item -LiteralPath "$bundle\Start-ApolloCI.ps1","$bundle\Prepare-LocalCiJob.ps1" -Destination "$ciRoot\bootstrap"
Copy-Item -LiteralPath $python -Destination "$ciRoot\downloads"
Expand-Archive -LiteralPath (Join-Path $bundle $assets.runner.file) -DestinationPath "$ciRoot\runner"
Expand-Archive -LiteralPath (Join-Path $bundle $assets.powershell.file) -DestinationPath "$ciRoot\pwsh"
$shell=New-Object -ComObject WScript.Shell
$shortcut=$shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath('CommonDesktopDirectory')) 'Apollo CI.lnk'))
$shortcut.TargetPath="$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
$shortcut.Arguments=@'
-NoProfile -ExecutionPolicy Bypass -NoExit -Command "if ($env:USERNAME -ine 'ApolloCI') { Write-Host 'Switch Windows user to ApolloCI, then open this shortcut. No password is needed.' -ForegroundColor Yellow } else { try { & 'C:\ApolloCI\bootstrap\Start-ApolloCI.ps1' } catch { Write-Host $_.Exception.Message -ForegroundColor Red } }"
'@
$shortcut.WorkingDirectory=[Environment]::GetFolderPath('CommonDesktopDirectory')
$shortcut.Description='Run Apollo CI from the dedicated ApolloCI Windows account'
$shortcut.Save()
$receipt=@{schema=1;installedAt=[DateTimeOffset]::UtcNow.ToString('o');userSid=$user.SID.Value;user='ApolloCI';runner='apollo-prox-windows';registered=$false;serviceInstalled=$false}
$receipt | ConvertTo-Json | Set-Content -LiteralPath "$bundle\installation-result.json" -Encoding UTF8
Write-Host 'Dedicated account and isolated tools installed. PROX will prepare the registration ticket. Then switch Windows user to ApolloCI and open the Apollo CI shortcut.'
