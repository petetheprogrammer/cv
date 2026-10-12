param([Parameter(Mandatory=$true)][string]$BundleDirectory,
      [Parameter(Mandatory=$true)][ValidatePattern('^S-1-5-21-[0-9-]+$')][string]$OwnerSid,
      [Parameter(Mandatory=$true)][string]$PythonExecutable,
      [ValidatePattern('^S-1-5-21-[0-9-]+$')][string]$MigrateUnusedAccountSid)
$ErrorActionPreference='Stop'
$ciRoot='C:\ApolloCI'
$principal=[Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Installing protected runner tools requires administrator approval.' }
$owner=Get-LocalUser -SID $OwnerSid
if (!$owner.Enabled -or $owner.Name -ieq 'ApolloCI') { throw 'Select the existing development account.' }
$bundle=(Resolve-Path -LiteralPath $BundleDirectory).Path
$assets=Get-Content -LiteralPath "$bundle\assets.json" -Raw | ConvertFrom-Json
foreach ($asset in @($assets.runner,$assets.powershell)) {
    if ((Get-FileHash -LiteralPath (Join-Path $bundle $asset.file) -Algorithm SHA256).Hash -ine $asset.sha256) { throw 'Official runner/tool archive hash mismatch.' }
}
$python=(Resolve-Path -LiteralPath $PythonExecutable).Path
$signature=Get-AuthenticodeSignature -LiteralPath $python
if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch '(?:^|, )O=Python Software Foundation(?:,|$)') { throw 'Python executable signature is not valid.' }
if ($MigrateUnusedAccountSid) {
    $legacy=Get-LocalUser -SID $MigrateUnusedAccountSid
    if ($legacy.Name -cne 'ApolloCI' -or $legacy.SID.Value -eq $OwnerSid -or
        (Get-CimInstance Win32_UserProfile | Where-Object SID -eq $MigrateUnusedAccountSid)) { throw 'Migration requires the exact unused ApolloCI account without a profile.' }
    if (!(Test-Path -LiteralPath $ciRoot) -or
        (Test-Path -LiteralPath "$ciRoot\runner\.runner") -or
        (Test-Path -LiteralPath "$ciRoot\bootstrap\runner-settings.json") -or
        (Get-Process -Name Runner.Listener,Runner.Worker -ErrorAction SilentlyContinue)) { throw 'Legacy installation is absent, already migrated, registered or running; inspect before changing it.' }
    # Inspect all existing paths before changing permissions. Never follow links.
    $pending=[Collections.Generic.Queue[string]]::new(); $pending.Enqueue($ciRoot)
    while ($pending.Count) {
        $directory=$pending.Dequeue()
        if ((Get-Item -LiteralPath $directory).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Runner installation may not contain links.' }
        foreach ($item in Get-ChildItem -LiteralPath $directory -Force) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Runner installation may not contain links.' }
            if ($item.PSIsContainer) { $pending.Enqueue($item.FullName) }
        }
    }
} elseif (Test-Path -LiteralPath $ciRoot) { throw 'ApolloCI already exists; inspect it rather than reinstalling.' }

function Set-PrivateDirectory([string]$Path,[Security.AccessControl.FileSystemRights]$Rights) {
    if (!(Test-Path -LiteralPath $Path)) { New-Item -ItemType Directory -Path $Path | Out-Null }
    $acl=[Security.AccessControl.DirectorySecurity]::new()
    $acl.SetAccessRuleProtection($true,$false)
    foreach ($entry in @(@('S-1-5-18','FullControl'),@('S-1-5-32-544','FullControl'),@($OwnerSid,$Rights))) {
        $rule=[Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.SecurityIdentifier]$entry[0],[Security.AccessControl.FileSystemRights]$entry[1],'ContainerInherit,ObjectInherit','None','Allow')
        $acl.AddAccessRule($rule)
    }
    Set-Acl -LiteralPath $Path -AclObject $acl
}
Set-PrivateDirectory $ciRoot ReadAndExecute
Set-PrivateDirectory "$ciRoot\bootstrap" ReadAndExecute
Set-PrivateDirectory "$ciRoot\downloads" ReadAndExecute
foreach ($directory in @('runner','pwsh','python','dotnet','toolcache','cache','registration')) { Set-PrivateDirectory "$ciRoot\$directory" Modify }
Copy-Item -LiteralPath "$bundle\Start-ApolloCI.ps1","$bundle\Prepare-LocalCiJob.ps1" -Destination "$ciRoot\bootstrap" -Force
@{schema=1;ownerSid=$OwnerSid;pythonBase=$python} | ConvertTo-Json | Set-Content -LiteralPath "$ciRoot\bootstrap\runner-settings.json" -Encoding UTF8
if (!$MigrateUnusedAccountSid) {
    Expand-Archive -LiteralPath (Join-Path $bundle $assets.runner.file) -DestinationPath "$ciRoot\runner"
    Expand-Archive -LiteralPath (Join-Path $bundle $assets.powershell.file) -DestinationPath "$ciRoot\pwsh"
}
$shell=New-Object -ComObject WScript.Shell
$shortcut=$shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath('CommonDesktopDirectory')) 'Apollo CI.lnk'))
$shortcut.TargetPath="$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
$shortcut.Arguments='-NoProfile -ExecutionPolicy Bypass -NoExit -Command "try { & ''C:\ApolloCI\bootstrap\Start-ApolloCI.ps1'' } catch { Write-Host $_.Exception.Message -ForegroundColor Red }"'
$shortcut.WorkingDirectory=[Environment]::GetFolderPath('CommonDesktopDirectory')
$shortcut.Description='Run Apollo CI in your current Windows session; Ctrl+C stops listening'
$shortcut.Save()
if ($MigrateUnusedAccountSid) { Disable-LocalUser -SID $MigrateUnusedAccountSid }
$receipt=@{schema=2;installedAt=[DateTimeOffset]::UtcNow.ToString('o');userSid=$OwnerSid;user=$owner.Name;runner='apollo-prox-windows';registered=$false;serviceInstalled=$false;disabledUnusedAccount=$MigrateUnusedAccountSid}
$receipt | ConvertTo-Json | Set-Content -LiteralPath "$bundle\installation-result.json" -Encoding UTF8
Write-Host 'Runner tools installed for your existing account. Open Apollo CI on your desktop; no Windows account switch is needed.'
