[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Root,
      [Parameter(Mandatory=$true)][string]$ReleaseDirectory,
      [Parameter(Mandatory=$true)][string]$PostgresRoot,
      [Parameter(Mandatory=$true)][string]$WinSWBinary,
      [Parameter(Mandatory=$true)][string]$RecoveryDirectory,
      [Parameter(Mandatory=$true)][string]$OperatorSid)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/Staging.Common.ps1"
$principal=New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Administrator approval is required to install staging services.' }
$plan=Get-StagingPlan $Root $ReleaseDirectory
$recovery=Assert-StagingPath $RecoveryDirectory
if (!(Test-Path -LiteralPath (Join-Path $recovery 'baseline.json'))) { throw 'A protected, verified recovery baseline is required before installation.' }
$pgRoot=Assert-StagingPath $PostgresRoot
$expected='b5066b7bbdfba1293e5d15cda3caaea88fbeab35bd5b38c41c913d492aadfc4f'
if ((Get-FileHash -LiteralPath $WinSWBinary -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expected) { throw 'WinSW checksum mismatch.' }
$db='ApolloLicensingDatabase'; $app='ApolloLicensingBackend'
$install=Join-Path $env:ProgramFiles 'ApolloLicensingStaging'
if (Test-Path -LiteralPath $install) { throw 'Existing service installation requires review; refusing overwrite.' }
[void](Assert-StagingPath $env:ProgramFiles)
foreach($name in @($db,$app)) { if(Get-Service $name -ErrorAction SilentlyContinue){throw 'Existing staging service requires review; refusing overwrite.'} }
foreach($tree in @($plan.Data,$plan.Release,(Join-Path $pgRoot 'bin'),(Join-Path $pgRoot 'lib'),(Join-Path $pgRoot 'share'))) {
    [void](Assert-StagingPath $tree)
    if(@(Get-ChildItem -LiteralPath $tree -Recurse -Force | Where-Object {$_.Attributes -band [IO.FileAttributes]::ReparsePoint}).Count){throw 'Redirected service data/binary tree requires review.'}
}
foreach($scope in @('Machine','User')) {
    $variables=[Environment]::GetEnvironmentVariables($scope)
    foreach($key in $variables.Keys) {
        if($key -match '^(ConnectionStrings__|Kestrel__|Security__|Bootstrap__|ASPNETCORE_URLS$|DOTNET_URLS$|URLS$)'){throw 'Conflicting persistent environment override requires review; values withheld.'}
    }
}
function Sc([string[]]$Arguments) { & sc.exe @Arguments | Out-Null; if($LASTEXITCODE){throw 'Staging service configuration failed; inspect partial installation before retrying.'} }
function Grant([string]$Path,[string]$Sid,[string]$Rights,[bool]$Inherit=$false) {
    $acl=Get-Acl -LiteralPath $Path
    $identity=New-Object Security.Principal.SecurityIdentifier($Sid)
    $flags=if($Inherit){'ContainerInherit,ObjectInherit'}else{'None'}
    $acl.AddAccessRule((New-Object Security.AccessControl.FileSystemAccessRule($identity,$Rights,$flags,'None','Allow')))
    Set-Acl -LiteralPath $Path -AclObject $acl
}
# Preserve existing ACLs for operator recovery. This manifest remains private.
$aclPaths=@($plan.Root,$plan.Data,$plan.Release,(Split-Path $plan.Release -Parent),$plan.Config,$plan.Cookies,$plan.Storage)+$plan.ReadFiles
$aclBackup=@($aclPaths | Select-Object -Unique | ForEach-Object {@{path=$_;sddl=(Get-Acl -LiteralPath $_).Sddl}})
[IO.File]::WriteAllText((Join-Path $recovery 'pre-service-acls.json'),($aclBackup | ConvertTo-Json -Depth 5))
New-Item -ItemType Directory -Path $install | Out-Null
$acl=New-Object Security.AccessControl.DirectorySecurity
$acl.SetAccessRuleProtection($true,$false)
foreach($sid in @('S-1-5-18','S-1-5-32-544')) {
    $identity=New-Object Security.Principal.SecurityIdentifier($sid)
    $acl.AddAccessRule((New-Object Security.AccessControl.FileSystemAccessRule($identity,'FullControl','ContainerInherit,ObjectInherit','None','Allow')))
}
Set-Acl -LiteralPath $install -AclObject $acl
Grant $install $OperatorSid 'ReadAndExecute' $true
foreach($name in @($db,$app)) {
    $binary=Join-Path $install ($name+'.exe')
    Copy-Item -LiteralPath $WinSWBinary -Destination $binary
    New-Service -Name $name -BinaryPathName ('"'+$binary+'"') -StartupType Manual | Out-Null
    Sc @('config',$name,'obj=',('NT SERVICE\'+$name))
    Sc @('sidtype',$name,'unrestricted')
    $sid=(New-Object Security.Principal.NTAccount('NT SERVICE',$name)).Translate([Security.Principal.SecurityIdentifier]).Value
    Grant $install $sid 'ReadAndExecute' $true
    Grant $plan.Root $sid 'ReadAndExecute'
    if(![Diagnostics.EventLog]::SourceExists($name)){New-EventLog -LogName Application -Source $name}
}
$dbSid=(New-Object Security.Principal.NTAccount('NT SERVICE',$db)).Translate([Security.Principal.SecurityIdentifier]).Value
$appSid=(New-Object Security.Principal.NTAccount('NT SERVICE',$app)).Translate([Security.Principal.SecurityIdentifier]).Value
$pgDest=Join-Path $install 'pgsql'
New-Item -ItemType Directory -Path $pgDest | Out-Null
foreach($folder in @('bin','lib','share')) {
    Copy-Item -LiteralPath (Join-Path $pgRoot $folder) -Destination (Join-Path $pgDest $folder) -Recurse
    foreach($file in Get-ChildItem -LiteralPath (Join-Path $pgRoot $folder) -Recurse -File) {
        $relative=$file.FullName.Substring($pgRoot.Length+1)
        if((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath (Join-Path $pgDest $relative)).Hash){throw 'Copied PostgreSQL binary/resource checksum mismatch.'}
    }
}
Grant $plan.Data $dbSid 'Modify' $true
Grant (Split-Path $plan.Release -Parent) $appSid 'ReadAndExecute'
Grant $plan.Release $appSid 'ReadAndExecute' $true
foreach($file in @($plan.Config)+$plan.ReadFiles){Grant $file $appSid 'Read'}
Grant $plan.Cookies $appSid 'Modify' $true
Grant $plan.Storage $appSid 'Modify' $true
$logs=Join-Path $plan.Root 'service-logs'
if(Test-Path $logs){throw 'Existing service-log directory requires review.'}
New-Item -ItemType Directory -Path $logs | Out-Null
Grant $logs $dbSid 'ReadAndExecute'; Grant $logs $appSid 'ReadAndExecute'
foreach($part in @('database','backend')){New-Item -ItemType Directory -Path (Join-Path $logs $part) | Out-Null}
Grant (Join-Path $logs 'database') $dbSid 'Modify' $true
Grant (Join-Path $logs 'backend') $appSid 'Modify' $true
$xml=& "$PSScriptRoot/New-StagingServiceXml.ps1" -Plan $plan -InstallDirectory $install
[IO.File]::WriteAllText((Join-Path $install ($db+'.xml')),$xml.Database,(New-Object Text.UTF8Encoding($false)))
[IO.File]::WriteAllText((Join-Path $install ($app+'.xml')),$xml.Backend,(New-Object Text.UTF8Encoding($false)))
Sc @('config',$db,'depend=','Tcpip')
Sc @('config',$app,'depend=',($db+'/Tcpip'))
foreach($name in @($db,$app)) {
    Sc @('failure',$name,'reset=','86400','actions=','restart/10000/restart/30000/restart/60000')
    Sc @('failureflag',$name,'1')
}
# Deliberately leave both services MANUAL and stopped. Handoff the positively
# identified user-level processes, verify health, then explicitly enable auto.
'Staging services installed stopped/manual with distinct virtual identities and restart recovery. No database, configuration, key or release binary was replaced. Complete the documented handoff before enabling automatic startup.'
