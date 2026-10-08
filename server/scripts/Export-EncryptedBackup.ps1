[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$VerifiedBackup,
    [Parameter(Mandatory=$true)][string]$Recipient,
    [Parameter(Mandatory=$true)][string]$AgeExecutable,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-fA-F0-9]{64}$')][string]$AgeSha256,
    [Parameter(Mandatory=$true)][string]$OutputFile
)
# Stream a strict allowlist directly into the maintained age implementation.
# No plaintext ZIP, private decryption identity, network transfer or credential prompt.
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
function LocalPath([string]$path) {
    if(![IO.Path]::IsPathRooted($path) -or $path.StartsWith('\\')){throw 'Use absolute local paths. Transfer only the final encrypted file to the other PC.'}
    $full=[IO.Path]::GetFullPath($path)
    for($part=$full;$part;$part=Split-Path -Parent $part){
        if((Test-Path -LiteralPath $part) -and ((Get-Item -LiteralPath $part -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Redirected paths are rejected.'}
    }
    return $full
}
function StartBinaryPipe([Diagnostics.Process]$child) {
    # .NET Framework / Windows PowerShell 5.1 has no StandardInputEncoding
    # property. Process.Start constructs an auto-flushing StreamWriter using
    # Console.InputEncoding; a BOM can be emitted before our first raw write.
    # Change only this process while creating that writer, restoring even on error.
    $previous=[Console]::InputEncoding
    try { [Console]::InputEncoding=New-Object Text.UTF8Encoding($false); return $child.Start() }
    finally { [Console]::InputEncoding=$previous }
}
$source=(LocalPath $VerifiedBackup).TrimEnd('\')
$age=LocalPath $AgeExecutable
$output=LocalPath $OutputFile
if($Recipient -cnotmatch '^age1[023456789acdefghjklmnpqrstuvwxyz]{58}$'){throw 'Use the public age recipient generated on the recovery PC, never its private identity.'}
if((Get-FileHash -LiteralPath $age -Algorithm SHA256).Hash -ine $AgeSha256){throw 'Encryption executable checksum mismatch.'}
if([IO.Path]::GetExtension($output) -ne '.age' -or (Test-Path -LiteralPath $output)){throw 'Choose a new .age output; existing backups will not be overwritten.'}
$receipt=Get-Content -LiteralPath (Join-Path $source 'verification.json') -Raw | ConvertFrom-Json
if($receipt.restoreVerified -ne $true -or $receipt.candidateMigrationsVerified -ne $true -or $receipt.rollbackReadinessVerified -ne $true){throw 'A successfully restored/verified backup is required.'}
if((Get-FileHash -LiteralPath (Join-Path $source 'database.dump')).Hash -ine $receipt.databaseDumpSha256){throw 'Verified database dump changed.'}
$names=@('database.dump','verification.json','before.snapshot','apollo-staging.json','sign.pfx','encrypt.pfx','https.pfx','lease.pem','https-public.pem','https-public.cer','postgres-admin.dpapi')
$files=New-Object 'System.Collections.Generic.List[string]'
foreach($name in $names){$path=LocalPath (Join-Path $source $name);if(!(Test-Path -LiteralPath $path -PathType Leaf)){throw 'A required backup component is missing.'};$files.Add($name)}
foreach($name in @('cookie-keys','packages')){
    $directory=LocalPath (Join-Path $source $name)
    if(!(Test-Path -LiteralPath $directory -PathType Container)){throw 'A required backup directory is missing.'}
    # Walk one level at a time; reject junctions before considering recursion.
    $pending=New-Object 'System.Collections.Generic.Queue[object]';$pending.Enqueue(@{Full=$directory;Relative=$name})
    while($pending.Count){$parent=$pending.Dequeue();foreach($item in Get-ChildItem -LiteralPath $parent.Full -Force){
        $checked=LocalPath $item.FullName
        # Build member names from directory entries, not substring offsets across
        # possibly different Windows 8.3/full-path representations.
        $relative=$parent.Relative+'/'+$item.Name
        if($item.PSIsContainer){$pending.Enqueue(@{Full=$checked;Relative=$relative})}else{$files.Add($relative)}
    }}
}
$info=New-Object Diagnostics.ProcessStartInfo
$info.FileName=$age;$info.Arguments='-r '+$Recipient
$info.UseShellExecute=$false;$info.CreateNoWindow=$true
$info.RedirectStandardInput=$true;$info.RedirectStandardOutput=$true;$info.RedirectStandardError=$true
$process=New-Object Diagnostics.Process;$process.StartInfo=$info
$tarInfo=New-Object Diagnostics.ProcessStartInfo
$tarInfo.FileName=Join-Path $env:SystemRoot 'System32\tar.exe'
$tarInfo.Arguments='-C "'+$source+'" -cf - --null -T -'
$tarInfo.UseShellExecute=$false;$tarInfo.CreateNoWindow=$true
$tarInfo.RedirectStandardInput=$true;$tarInfo.RedirectStandardOutput=$true;$tarInfo.RedirectStandardError=$true
$tar=New-Object Diagnostics.Process;$tar.StartInfo=$tarInfo
$stream=$null;$success=$false;$started=$false;$tarStarted=$false
try{
    $stream=[IO.File]::Open($output,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    $null=StartBinaryPipe $process
    $started=$true
    $copy=$process.StandardOutput.BaseStream.CopyToAsync($stream)
    $errors=$process.StandardError.ReadToEndAsync()
    $null=StartBinaryPipe $tar;$tarStarted=$true
    $tarErrors=$tar.StandardError.ReadToEndAsync()
    $archiveCopy=$tar.StandardOutput.BaseStream.CopyToAsync($process.StandardInput.BaseStream)
    $list=$files -join [char]0
    $listBytes=[Text.Encoding]::UTF8.GetBytes($list+[char]0)
    # We write binary bytes, never the StreamWriter. Closing the writer can
    # emit its console-encoding BOM (GitHub Windows uses UTF-8 with a BOM),
    # making tar treat the preamble as part of an allowlisted filename. Explicit
    # no-BOM input encoding at startup also prevents the initial AutoFlush preamble.
    $tar.StandardInput.BaseStream.Write($listBytes,0,$listBytes.Length);$tar.StandardInput.BaseStream.Close()
    if(!$tar.WaitForExit(300000)){throw 'Backup archiving timed out.'}
    $null=$archiveCopy.GetAwaiter().GetResult();$null=$tarErrors.GetAwaiter().GetResult()
    # Likewise, do not append a text preamble to the tar stream passed to age.
    $process.StandardInput.BaseStream.Close()
    if($tar.ExitCode -ne 0){throw 'Backup archiving failed.'}
    if(!$process.WaitForExit(300000)){throw 'Backup encryption timed out.'}
    $null=$copy.GetAwaiter().GetResult();$null=$errors.GetAwaiter().GetResult()
    if($process.ExitCode -ne 0){throw 'Encryption failed; partial output is not a usable backup.'}
    $stream.Dispose();$stream=$null;$success=$true
    Write-Output ('Encrypted backup created. SHA256: '+(Get-FileHash -LiteralPath $output).Hash.ToLowerInvariant())
    Write-Output 'Copy the .age file to the other PC, verify its checksum there, then decrypt and restore in isolation. This command has not verified off-PC recovery.'
} finally {
    if($tarStarted -and !$tar.HasExited){$tar.Kill()}
    $tar.Dispose()
    if($started -and !$process.HasExited){$process.Kill()}
    if($stream){$stream.Dispose()}
    $process.Dispose()
    if(!$success -and (Test-Path -LiteralPath $output)){Write-Warning 'Partial encrypted output retained; do not use it as recovery evidence.'}
}
