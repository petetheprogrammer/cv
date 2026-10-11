param(
    [Parameter(Mandatory=$true)][string]$ConsoleAddress,
    [ValidateRange(10,60)][int]$Seconds=45,
    [string]$OutputRoot=(Join-Path $env:LOCALAPPDATA 'ApolloNativeRemotePlay\private-captures')
)
$ErrorActionPreference='Stop'
$address=$null
if(![Net.IPAddress]::TryParse($ConsoleAddress,[ref]$address) -or $address.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork){throw 'Supply a private PS5 IPv4 address.'}
$octets=$address.GetAddressBytes()
if(!($octets[0] -eq 10 -or ($octets[0] -eq 172 -and $octets[1] -ge 16 -and $octets[1] -le 31) -or ($octets[0] -eq 192 -and $octets[1] -eq 168))){throw 'Only a private LAN console address is accepted.'}
$principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if(!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Windows Packet Monitor requires an administrator PowerShell. No capture was started.'}
function Invoke-Pktmon([string[]]$Arguments){
    $result=(& "$env:SystemRoot\System32\pktmon.exe" @Arguments 2>&1 | Out-String)
    if($LASTEXITCODE -ne 0){throw "Packet Monitor refused the operation (exit $LASTEXITCODE)."}
    return $result
}
$status=Invoke-Pktmon @('status')
if($status.Trim() -notmatch '(?i)^Packet Monitor is not running\.?$'){throw 'An existing or unknown Packet Monitor session is present. It was left untouched.'}
$filters=Invoke-Pktmon @('filter','list')
if($filters.Trim() -notmatch '(?i)^(?:No (?:packet )?filters\.?|(?:Packet Filters:\s*)?None\.?)$'){throw 'Existing or unrecognized Packet Monitor filters were left untouched. A separate capture needs review.'}
$directory=Join-Path ([IO.Path]::GetFullPath($OutputRoot)) ([guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $directory | Out-Null
$acl=[Security.AccessControl.DirectorySecurity]::new()
$acl.SetAccessRuleProtection($true,$false)
foreach($sid in @([Security.Principal.WindowsIdentity]::GetCurrent().User,[Security.Principal.SecurityIdentifier]::new('S-1-5-18'))){
    $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new($sid,'FullControl','ContainerInherit,ObjectInherit','None','Allow'))
}
Set-Acl -LiteralPath $directory -AclObject $acl
$filterName='ApolloRP-'+[guid]::NewGuid().ToString('N')
$capture=Join-Path $directory 'console-session.etl'
$added=$false;$started=$false
$ownedFilters=''
try{
    Invoke-Pktmon @('filter','add',$filterName,'-i',$ConsoleAddress) | Out-Null
    $added=$true
    $ownedFilters=Invoke-Pktmon @('filter','list')
    Invoke-Pktmon @('start','--capture','--comp','nics','--pkt-size','0','--file-size','64','--file-name',$capture) | Out-Null
    $started=$true
    Write-Host "Recording only this PC's traffic to/from the chosen PS5 for $Seconds seconds. Reconnect Sony Remote Play now and leave the PS5 on its home screen. No password entry is needed."
    Start-Sleep -Seconds $Seconds
} finally {
    if($started){Invoke-Pktmon @('stop') | Out-Null}
    if($added){
        # This Windows version only supports removing ALL filters. Clear them
        # only when the previously empty list still matches our exact snapshot.
        $currentFilters=Invoke-Pktmon @('filter','list')
        if($currentFilters -ceq $ownedFilters){Invoke-Pktmon @('filter','remove') | Out-Null}
        else {Write-Warning 'Filter state changed during capture. Filters were left untouched; review them locally.'}
    }
}
Invoke-Pktmon @('etl2pcap',$capture,'--out',(Join-Path $directory 'console-session.pcapng')) | Out-Null
Write-Host "Private local capture saved to $directory"
Write-Host 'Do not upload the capture or paste packet contents into chat. It can contain session material.'
