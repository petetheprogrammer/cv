# Separate desktop publication queue. Never imports backend maintenance/service code.
. "$PSScriptRoot/HostOperations.Common.ps1"
# This can be launched by Python inside pwsh; load Windows PowerShell's own cmdlets.
Import-Module (Join-Path $PSHOME 'Modules/Microsoft.PowerShell.Utility/Microsoft.PowerShell.Utility.psd1') -ErrorAction Stop
Add-Type -AssemblyName System.Net.Http

function Assert-DesktopRequest($Request) {
    $fields=@('schema','action','hostId','approvalRun')
    if($Request.schema -isnot [int] -or $Request.schema -ne 1 -or $Request.hostId -cnotmatch '^[a-z][a-z0-9-]{0,31}$' -or
       $Request.action -cnotin @('publish','prepare','pause','resume','cancel','status') -or
       [string]$Request.approvalRun -cnotmatch '^[1-9][0-9]{0,19}$'){throw 'DESKTOP_REQUEST'}
    if($Request.action -in @('publish','prepare')){
        $fields+=@('commit','verificationRun','releaseId','version','manifestSha256','candidateSha256','timing','notBefore','windowStart','windowEnd','timeZone','days')
        if([string]$Request.releaseId -cnotmatch '^[1-9][0-9]{0,19}$' -or
           $Request.manifestSha256 -cnotmatch '^[a-f0-9]{64}$' -or $Request.candidateSha256 -cnotmatch '^[a-f0-9]{64}$' -or
           $Request.version -cnotmatch '^(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})$' -or
           $Request.timeZone -cne 'Eastern Standard Time'){throw 'DESKTOP_REQUEST'}
        Assert-DeploymentRequest (ConvertTo-DesktopSchedule $Request)
    }
    if(@($Request.PSObject.Properties.Name | Where-Object {$_ -cnotin $fields}).Count){throw 'DESKTOP_REQUEST_FIELDS'}
}
function ConvertTo-DesktopSchedule($Request) {
    return [pscustomobject]@{schema=1;action='deploy';approvalRun=$Request.approvalRun;commit=$Request.commit;verificationRun=$Request.verificationRun;
        timing=$Request.timing;notBefore=$Request.notBefore;windowStart=$Request.windowStart;windowEnd=$Request.windowEnd;timeZone=$Request.timeZone;days=@($Request.days)}
}
function Assert-DesktopApproval($Run,$Settings) {
    if($Run.path -cne '.github/workflows/desktop-releases.yml' -or $Run.event -cne 'workflow_dispatch' -or
       $Run.head_branch -cne 'main' -or $Run.head_repository.full_name -ine $Settings.repository -or
       $Run.actor.login -ine $Settings.owner -or $Run.triggering_actor.login -ine $Settings.owner -or
       $Run.status -cne 'completed' -or $Run.conclusion -cne 'success'){throw 'DESKTOP_APPROVAL'}
}
function Get-NewDesktopRuns($Settings,[long]$LastRun,[string]$Token) {
    $all=[Collections.Generic.List[object]]::new()
    for($page=1;$page -le 20;$page++){
        $response=Invoke-DeploymentApi $Settings.repository "actions/workflows/desktop-releases.yml/runs?event=workflow_dispatch&branch=main&status=success&per_page=100&page=$page" $Token
        foreach($run in @($response.workflow_runs)){
            if([long]$run.id -gt $LastRun -and [DateTimeOffset]::Parse($run.created_at) -gt [DateTimeOffset]::Parse($Settings.acceptAfter)){$all.Add($run)}
        }
        if(@($response.workflow_runs).Count -lt 100 -or @($response.workflow_runs | Where-Object {[long]$_.id -le $LastRun -or [DateTimeOffset]::Parse($_.created_at) -le [DateTimeOffset]::Parse($Settings.acceptAfter)}).Count){return $all.ToArray()}
    }
    throw 'DESKTOP_BACKLOG'
}
function Get-DesktopManifest([string]$Path,[string]$Pin,[string]$Feed,[switch]$Historical) {
    if((Get-Item -LiteralPath $Path).Length -gt 16384){throw 'DESKTOP_MANIFEST_SIZE'}
    $envelope=Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
    if(@($envelope.PSObject.Properties).Count -ne 2){throw 'DESKTOP_MANIFEST'}
    $payload=[Convert]::FromBase64String($envelope.payload);$signature=[Convert]::FromBase64String($envelope.signature)
    $spki=[Convert]::FromBase64String($Pin)
    $prefix='3059301306072a8648ce3d020106082a8648ce3d03010703420004'
    if($spki.Length -ne 91 -or [BitConverter]::ToString($spki,0,27).Replace('-','').ToLowerInvariant() -cne $prefix -or $signature.Length -ne 64){throw 'DESKTOP_SIGNATURE'}
    $blob=New-Object byte[] 72
    [Array]::Copy([Text.Encoding]::ASCII.GetBytes('ECS1'),0,$blob,0,4);$blob[4]=32
    [Array]::Copy($spki,27,$blob,8,64)
    $key=[Security.Cryptography.CngKey]::Import($blob,[Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
    $verifier=[Security.Cryptography.ECDsaCng]::new($key)
    try{
        $verifier.HashAlgorithm=[Security.Cryptography.CngAlgorithm]::Sha256
        $message=[byte[]]([Text.Encoding]::UTF8.GetBytes("apollo-update-v1`n")+$payload)
        if(!$verifier.VerifyData($message,$signature)){throw 'DESKTOP_SIGNATURE'}
    }finally{$verifier.Dispose();$key.Dispose()}
    $value=[Text.Encoding]::UTF8.GetString($payload) | ConvertFrom-Json
    foreach($number in @($value.schema,$value.sequence,$value.published,$value.expires,$value.artifact.size)){
        if($number -isnot [int] -and $number -isnot [long]){throw 'DESKTOP_MANIFEST'}
    }
    if(@($value.PSObject.Properties).Count -ne 10 -or @($value.artifact.PSObject.Properties).Count -ne 5 -or
       $value.notes -isnot [array] -or
       @($value.notes | Where-Object {$_ -isnot [string] -or !$_.Trim() -or $_.Length -gt 200 -or $_ -match '[\r\n]'}).Count){throw 'DESKTOP_MANIFEST'}
    $now=[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
    $file="ApolloProject.Apollo-$($value.version)-beta-full.nupkg"
    $feedUri=[uri]$Feed
    if($feedUri.Scheme -cne 'https' -or !$feedUri.IsDefaultPort -or $feedUri.UserInfo -or $feedUri.Query -or $feedUri.Fragment -or $feedUri.AbsolutePath -cne '/manifest.json'){throw 'DESKTOP_FEED'}
    if($value.schema -ne 1 -or $value.packageId -cne 'ApolloProject.Apollo' -or $value.platform -cne 'win-x64' -or $value.channel -cne 'beta' -or
       $value.version -cnotmatch '^(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})$' -or
       $value.sequence -lt 1 -or $value.sequence -gt 9007199254740991 -or $value.published -lt 1 -or $value.published -gt ($now+300) -or
       (!$Historical -and $value.expires -le $now) -or $value.expires -le $value.published -or ($value.expires-$value.published) -gt 2592000 -or
       $value.artifact.fileName -cne $file -or $value.artifact.url -cne ([uri]::new($feedUri,$file)).AbsoluteUri -or
       $value.artifact.size -lt 1 -or $value.artifact.size -gt 2147483648 -or $value.artifact.sha256 -cnotmatch '^[a-f0-9]{64}$' -or
       $value.artifact.sha1 -cnotmatch '^[a-f0-9]{40}$' -or @($value.notes).Count -lt 1 -or @($value.notes).Count -gt 2){throw 'DESKTOP_MANIFEST'}
    return $value
}
function Assert-DesktopPublication([string]$Directory,$Settings,$Request) {
    $root=Assert-LocalDeploymentPath $Directory
    $manifest=Join-Path $root 'manifest.json'
    if((Get-FileHash -LiteralPath $manifest).Hash.ToLowerInvariant() -cne $Request.manifestSha256){throw 'DESKTOP_MANIFEST_HASH'}
    $value=Get-DesktopManifest $manifest $Settings.publicSpki $Settings.manifestUrl
    if($value.version -cne $Request.version){throw 'DESKTOP_VERSION'}
    $index=Get-Content -LiteralPath (Join-Path $root 'publication.json') -Raw | ConvertFrom-Json
    $names=@('manifest.json',$value.artifact.fileName,'ApolloProject.Apollo-beta-Setup.exe')
    if($index.schema -ne 2 -or $index.privateTest -isnot [bool] -or $index.privateTest -ne $false -or
       $index.unsignedBeta -isnot [bool] -or $index.unsignedBeta -ne $true -or @($index.files).Count -ne 3){throw 'DESKTOP_INDEX'}
    $seen=@{}
    foreach($file in $index.files){
        if($file.file -cnotin $names -or $seen.ContainsKey($file.file) -or $file.sha256 -cnotmatch '^[a-f0-9]{64}$'){throw 'DESKTOP_INDEX'}
        $seen[$file.file]=$true;$path=Assert-LocalDeploymentPath (Join-Path $root $file.file) $root
        if((Get-Item -LiteralPath $path).Length -ne $file.size -or (Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant() -cne $file.sha256){throw 'DESKTOP_FILE_HASH'}
    }
    $package=@($index.files | Where-Object file -CEQ $value.artifact.fileName)[0]
    if($package.size -ne $value.artifact.size -or $package.sha256 -cne $value.artifact.sha256){throw 'DESKTOP_PACKAGE_HASH'}
    return $value
}
function Publish-DesktopReport($Settings,$State,[string]$Token) {
    $commit=if($null -ne $State.published){$State.published.commit}else{$Settings.initialCommit}
    $version=if($null -ne $State.published){$State.published.version}else{''}
    $pending=if($null -ne $State.pending){[long]$State.pending.request.approvalRun}else{0L}
    $description=ConvertTo-Json -InputObject @(1,[bool]$State.paused,$State.phase,$version,$pending,[long]$State.lastRun,$State.reason) -Compress
    if($description.Length -gt 140){throw 'DESKTOP_REPORT_SIZE'}
    if($State.report.description -ceq $description -and $State.report.commit -ceq $commit -and $State.report.at -and
       [DateTimeOffset]::UtcNow -lt [DateTimeOffset]::Parse($State.report.at).AddMinutes(5)){return}
    if(!$State.report.id -or $State.report.commit -cne $commit){
        $deployment=Invoke-HostWriteApi $Settings.repository 'deployments' $Token @{
            ref=$commit;task='apollo:desktop';auto_merge=$false;required_contexts=@();environment=("apollo-desktop-"+$Settings.hostId)
            description='Apollo desktop publication observation';transient_environment=$false;production_environment=$true
            payload=@{schema=1;kind='apollo-desktop';hostId=$Settings.hostId;agentVersion=1}}
        if($deployment.sha -cne $commit){throw 'DESKTOP_REPORT_COMMIT'}
        $State.report.id=[long]$deployment.id;$State.report.commit=$commit
    }
    $status=switch($State.phase){publishing{'in_progress'} queued{'pending'} failed{'failure'} offline{'error'} recovery{'error'} default{'success'}}
    $null=Invoke-HostWriteApi $Settings.repository "deployments/$($State.report.id)/statuses" $Token @{state=$status;description=$description;auto_inactive=$false}
    $State.report.description=$description;$State.report.at=[DateTimeOffset]::UtcNow.ToString('o');$State.report.error=$null
}
function Test-DesktopOrigin($Settings,[string]$ManifestHash) {
    $service=Get-CimInstance Win32_Service -Filter "Name='SleetVisionUpdateBeta'"
    if(!$service -or $service.State -ne 'Running' -or $service.PathName.Replace('/','\') -ine ('"'+$Settings.originExe.Replace('/','\')+'"')){return $false}
    $appRoot=Split-Path -Parent $Settings.originExe
    $actual=@(Get-ChildItem -LiteralPath $appRoot -Recurse -File)
    if($actual.Count -ne @($Settings.originFiles.PSObject.Properties).Count){return $false}
    foreach($file in $Settings.originFiles.PSObject.Properties){
        $path=Assert-LocalDeploymentPath (Join-Path $appRoot $file.Name) $appRoot
        if(!(Test-Path -LiteralPath $path -PathType Leaf) -or (Get-FileHash -LiteralPath $path).Hash -cne $file.Value){return $false}
    }
    try{
        $result=Invoke-WebRequest -UseBasicParsing -Uri "http://127.0.0.1:$($Settings.port)/manifest.json" -TimeoutSec 5 -MaximumRedirection 0
        $hash=[Security.Cryptography.SHA256]::Create()
        try{$bytes=$result.RawContentStream.ToArray();return [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-','').ToLowerInvariant() -ceq $ManifestHash}finally{$hash.Dispose()}
    }catch{return $false}
}
function Set-DesktopOriginConfig($Settings,$Config) {
    Stop-Service -Name SleetVisionUpdateBeta -ErrorAction Stop
    Write-DeploymentJson $Settings.originConfig $Config
    Start-Service -Name SleetVisionUpdateBeta -ErrorAction Stop
}
function Wait-DesktopOrigin($Settings,[string]$Hash) {
    $deadline=[DateTime]::UtcNow.AddSeconds(30)
    do{if(Test-DesktopOrigin $Settings $Hash){return};Start-Sleep -Milliseconds 500}while([DateTime]::UtcNow -lt $deadline)
    throw 'DESKTOP_HEALTH'
}
function Restore-DesktopSwitch($Settings,[string]$Journal) {
    $record=Get-Content -LiteralPath $Journal -Raw | ConvertFrom-Json
    Set-DesktopOriginConfig $Settings $record.previousConfig
    Wait-DesktopOrigin $Settings $record.previousHash
    [IO.File]::Move($Journal,($Journal+'.recovered-'+[guid]::NewGuid().ToString('N')))
}
function Invoke-DesktopPublish($Settings,$State,[string]$AgentHome,[scriptblock]$StillApproved) {
    $request=$State.pending.request;$directory=$State.pending.directory
    $value=Assert-DesktopPublication $directory $Settings $request
    if($null -ne $State.published){
        if($value.sequence -le $State.published.sequence -or [version]$value.version -lt [version]$State.published.version){throw 'DESKTOP_REPLAY'}
    }
    $previous=Get-Content -LiteralPath $Settings.originConfig -Raw | ConvertFrom-Json
    if($previous.port -ne $Settings.port -or $previous.allowUnsignedBeta -ne $true){throw 'DESKTOP_ORIGIN_CONFIG'}
    $previousManifest=Join-Path $previous.root 'manifest.json'
    $previousHash=(Get-FileHash -LiteralPath $previousManifest).Hash.ToLowerInvariant()
    $prior=Get-DesktopManifest $previousManifest $Settings.publicSpki $Settings.manifestUrl -Historical
    if($value.sequence -le $prior.sequence -or [version]$value.version -lt [version]$prior.version){throw 'DESKTOP_REPLAY'}
    if(!(Test-DesktopOrigin $Settings $previousHash)){throw 'DESKTOP_IDENTITY'}
    $destination=Join-Path $Settings.publications ("release-$($request.approvalRun)-"+[guid]::NewGuid().ToString('N'))
    $null=Assert-LocalDeploymentPath $destination $Settings.publications
    $null=New-Item -ItemType Directory -Path $destination
    foreach($name in @('publication.json','manifest.json',$value.artifact.fileName,'ApolloProject.Apollo-beta-Setup.exe')){Copy-Item -LiteralPath (Join-Path $directory $name) -Destination $destination}
    $null=Assert-DesktopPublication $destination $Settings $request
    # Recheck schedule/newer approvals after downloads and hashing, before a service change.
    if(!(Test-DeploymentDue (ConvertTo-DesktopSchedule $request) $State.paused) -or !(& $StillApproved)){return $null}
    $journal=Join-Path $AgentHome 'desktop-transaction.json'
    $previousPublished=$State.published;$previousPending=$State.pending
    Write-DeploymentJson $journal @{previousConfig=$previous;previousHash=$previousHash;previousPublished=$previousPublished;approvalRun=$request.approvalRun}
    try{
        Set-DesktopOriginConfig $Settings @{root=$destination;port=$Settings.port;allowUnsignedBeta=$true}
        Wait-DesktopOrigin $Settings $request.manifestSha256
        $result=[pscustomobject]@{commit=$request.commit;version=$value.version;sequence=$value.sequence;manifestSha256=$request.manifestSha256;approvalRun=$request.approvalRun}
        # State becomes durable before retiring the recovery journal.
        $State.published=$result;$State.pending=$null;$State.phase='published';$State.reason='';$State.lastFailure=$null
        Write-DeploymentJson (Join-Path $AgentHome 'state.json') $State
        [IO.File]::Move($journal,($journal+'.complete-'+$request.approvalRun))
        return $result
    }catch{
        Restore-DesktopSwitch $Settings $journal
        $State.published=$previousPublished;$State.pending=$previousPending
        throw
    }
}
