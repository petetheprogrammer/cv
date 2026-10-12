[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$AgentHome,[switch]$Status)
. "$PSScriptRoot/Desktop.Common.ps1"
$AgentHome=Assert-LocalDeploymentPath $AgentHome
$statePath=Join-Path $AgentHome 'state.json'
if($Status){Get-Content -LiteralPath $statePath;exit 0}
try{$lock=[IO.File]::Open((Join-Path $AgentHome 'agent.lock'),'OpenOrCreate','ReadWrite','None')}catch [IO.IOException]{exit 0}
$state=$null;$token=$null;$settings=$null;$processing=0L;$publishing=$false
function Report-Desktop {
    try{Publish-DesktopReport $settings $state $token}catch{$state.report.error='report_unavailable'}
    Write-DeploymentJson $statePath $state
}
function Verify-DesktopSource($request){
    $approval=Invoke-DeploymentApi $settings.repository "actions/runs/$($request.approvalRun)" $token
    Assert-DesktopApproval $approval $settings
    if($approval.head_sha -cne $request.commit){throw 'DESKTOP_SOURCE'}
    $run=Invoke-DeploymentApi $settings.repository "actions/runs/$($request.verificationRun)" $token
    $jobs=Invoke-DeploymentApi $settings.repository "actions/runs/$($request.verificationRun)/attempts/$($run.run_attempt)/jobs?per_page=100" $token
    Assert-HostVerification $run $jobs.jobs $settings $request.commit
}
try{
    $settings=Get-Content -LiteralPath (Join-Path $AgentHome 'settings.json') -Raw | ConvertFrom-Json
    $state=Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
    if($settings.schema -ne 1 -or $state.schema -ne 1){throw 'DESKTOP_AGENT_VERSION'}
    $journal=Join-Path $AgentHome 'desktop-transaction.json'
    if(Test-Path -LiteralPath $journal){
        $record=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
        Restore-DesktopSwitch $settings $journal
        $state.published=$record.previousPublished;$state.paused=$true;$state.phase='recovery';$state.reason='switch_interrupted'
        Write-DeploymentJson $statePath $state
    }
    Add-Type -AssemblyName System.Security
    $plain=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($settings.tokenFile),$null,[Security.Cryptography.DataProtectionScope]::LocalMachine)
    try{$token=[Text.Encoding]::UTF8.GetString($plain)}finally{[Array]::Clear($plain,0,$plain.Length)}
    foreach($summary in @(Get-NewDesktopRuns $settings ([long]$state.lastRun) $token | Sort-Object {[long]$_.id})){
        if($summary.actor.login -ine $settings.owner -or $summary.triggering_actor.login -ine $settings.owner){continue}
        $processing=[long]$summary.id
        $run=Invoke-DeploymentApi $settings.repository "actions/runs/$($summary.id)" $token
        Assert-DesktopApproval $run $settings
        $artifacts=Invoke-DeploymentApi $settings.repository "actions/runs/$($run.id)/artifacts?per_page=100" $token
        $matches=@($artifacts.artifacts | Where-Object name -CEQ "desktop-request-$($run.id)")
        if($matches.Count -ne 1){throw 'DESKTOP_ARTIFACT'}
        $folder=Join-Path $AgentHome ('inbox/'+$run.id+'-'+[guid]::NewGuid().ToString('N'))
        $null=New-Item -ItemType Directory -Path $folder
        Save-DeploymentArtifact $settings.repository $matches[0] $token (Join-Path $folder 'request.zip') -MaxBytes 5368709120
        $content=Join-Path $folder 'content'
        Expand-DeploymentArchive (Join-Path $folder 'request.zip') $content -MaxBytes 5368709120
        $path=Join-Path $content 'request.json'
        if((Get-Item -LiteralPath $path).Length -gt 16384){throw 'DESKTOP_REQUEST_SIZE'}
        $request=Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
        Assert-DesktopRequest $request
        if([string]$request.approvalRun -cne [string]$run.id){throw 'DESKTOP_REQUEST_ID'}
        if($request.hostId -cne $settings.hostId){$state.lastRun=[long]$run.id;continue}
        switch($request.action){
            prepare{} # Installation is an explicit local administrator operation, never a queued publication.
            publish{
                Verify-DesktopSource $request
                $null=Assert-DesktopPublication $content $settings $request
                $state.pending=[pscustomobject]@{request=$request;directory=$content};$state.phase='queued';$state.reason=''
            }
            pause{$state.paused=$true;$state.phase='paused'}
            resume{$state.paused=$false;$state.phase='idle';$state.reason=''}
            cancel{$state.pending=$null;$state.phase='idle';$state.reason=''}
            status{}
        }
        $state.lastRun=[long]$run.id;$processing=0L;Write-DeploymentJson $statePath $state
    }
    $state.lastPoll=[DateTimeOffset]::UtcNow.ToString('o')
    if($null -ne $state.pending -and !$state.paused){
        $request=$state.pending.request
        if($request.timing -eq 'at' -and [DateTimeOffset]::UtcNow -ge (Get-DeploymentInstant $request.notBefore).AddHours(1)){
            $state.paused=$true;$state.phase='failed';$state.reason='window_missed'
        }elseif(Test-DeploymentDue (ConvertTo-DesktopSchedule $request) $state.paused){
            Verify-DesktopSource $request
            $publishing=$true;$state.phase='publishing';Report-Desktop
            $result=Invoke-DesktopPublish $settings $state $AgentHome -StillApproved {
                $new=@(Get-NewDesktopRuns $settings ([long]$state.lastRun) $token | Where-Object {$_.actor.login -ieq $settings.owner -and $_.triggering_actor.login -ieq $settings.owner})
                return $new.Count -eq 0
            }
            if($null -eq $result){$state.phase='queued'}
            $publishing=$false
        }
    }
    if(!(Test-DesktopOrigin $settings $state.published.manifestSha256)){$state.phase='offline';$state.reason='origin_unavailable'}
    elseif($state.phase -notin @('failed','recovery')){
        if($state.paused){$state.phase='paused'}elseif($null -ne $state.pending){$state.phase='queued'}else{$state.phase='published'}
        $state.reason=''
    }
    Report-Desktop
}catch{
    if($null -ne $state){
        $transient=$_.Exception -is [Net.WebException] -or $_.Exception -is [Net.Http.HttpRequestException] -or $_.Exception -is [Threading.Tasks.TaskCanceledException]
        $state.lastFailure=[DateTimeOffset]::UtcNow.ToString('o')
        if($transient -and !$publishing){$state.phase='offline';$state.reason='poll_unavailable'}
        else{
            $state.paused=$true;$state.phase='failed';$state.reason='publication_failed'
            if($_.Exception.Message -cmatch '^DESKTOP_([A-Z_]{1,24})$'){$state.reason=$Matches[1].ToLowerInvariant()}
            if($processing -gt [long]$state.lastRun){$state.lastRun=$processing}
        }
        Report-Desktop
    }
    throw 'Desktop publication failed. The queue is paused when a release failed; inspect protected host state. No backend action was requested.'
}finally{$token=$null;$lock.Dispose()}
