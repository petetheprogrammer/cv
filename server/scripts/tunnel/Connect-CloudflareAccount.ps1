[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$binary = & (Join-Path $PSScriptRoot 'Get-Cloudflared.ps1')
$directory = Join-Path ([Environment]::GetFolderPath('UserProfile')) '.cloudflared'
if (!(Test-Path -LiteralPath $directory)) {
    New-Item -ItemType Directory -Path $directory | Out-Null
    $acl = New-Object Security.AccessControl.DirectorySecurity
    $acl.SetAccessRuleProtection($true, $false)
    foreach ($sid in @([Security.Principal.WindowsIdentity]::GetCurrent().User.Value, 'S-1-5-18', 'S-1-5-32-544')) {
        $identity = New-Object Security.Principal.SecurityIdentifier($sid)
        $acl.AddAccessRule((New-Object Security.AccessControl.FileSystemAccessRule($identity, 'FullControl', 'ContainerInherit,ObjectInherit', 'None', 'Allow')))
    }
    Set-Acl -LiteralPath $directory -AclObject $acl
}
if (Test-Path -LiteralPath (Join-Path $directory 'cert.pem')) {
    Write-Output 'An existing Cloudflare account certificate is present; it was not overwritten.'
    exit 0
}
# cloudflared opens the official login browser. Consume output in memory only:
# login URLs and authentication material must never enter transcripts/artifacts.
$start = New-Object Diagnostics.ProcessStartInfo
$start.FileName = $binary
$start.Arguments = 'tunnel login'
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardOutput = $true
$start.RedirectStandardError = $true
$process = New-Object Diagnostics.Process
$process.StartInfo = $start
[void]$process.Start()
$stdout = $process.StandardOutput.ReadToEndAsync()
$stderr = $process.StandardError.ReadToEndAsync()
Write-Output 'Complete Cloudflare login/MFA in the opened browser, then authorize sleetvision.com. No route is created by login.'
if (!$process.WaitForExit(600000)) { $process.Kill(); throw 'Browser login timed out. Re-run this script when ready.' }
$stdout = $null; $stderr = $null
if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath (Join-Path $directory 'cert.pem'))) {
    throw 'Cloudflare account authentication was not completed. No credential output was logged.'
}
Write-Output 'Cloudflare account authentication completed; certificate remains outside the repository.'
