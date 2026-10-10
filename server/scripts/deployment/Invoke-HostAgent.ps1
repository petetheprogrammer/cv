[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$AgentHome,[switch]$Status)
. "$PSScriptRoot/Host.Common.ps1"
. "$PSScriptRoot/Maintenance.Common.ps1"
Add-Type -AssemblyName System.Net.Http
$AgentHome=Assert-LocalDeploymentPath $AgentHome
$statePath=Join-Path $AgentHome 'state.json'
if ($Status) { Get-Content -LiteralPath $statePath; exit 0 }
try { $lock=[IO.File]::Open((Join-Path $AgentHome 'agent.lock'),'OpenOrCreate','ReadWrite','None') }
catch [IO.IOException] { exit 0 }
$state=$null; $settings=$null; $token=$null; $processing=0L; $stage='startup'
function Report-Host {
    try { Publish-HostReport $settings $state $token }
    catch { $state.report.error='report_unavailable' }
    Write-DeploymentJson $statePath $state
}
function Verify-Source($request) {
    $approval=Invoke-DeploymentApi $settings.repository "actions/runs/$($request.approvalRun)" $token
    Assert-HostApproval $approval $settings
    if ($approval.head_sha -cne $request.commit) { throw 'AUTO_SOURCE_MISMATCH' }
    $run=Invoke-DeploymentApi $settings.repository "actions/runs/$($request.verificationRun)" $token
    $jobs=Invoke-DeploymentApi $settings.repository "actions/runs/$($request.verificationRun)/jobs?per_page=100" $token
    Assert-HostVerification $run $jobs.jobs $settings $request.commit
}
try {
    $settings=Get-Content -LiteralPath (Join-Path $AgentHome 'settings.json') -Raw | ConvertFrom-Json
    $state=Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
    if ($settings.schema -ne 2 -or $state.schema -ne 2) { throw 'AUTO_AGENT_VERSION' }
    Restore-HostRehearsal $settings $AgentHome
    # Recovery is local and precedes any network operation.
    $journal=Join-Path $AgentHome 'transaction.json'
    if (Test-Path -LiteralPath $journal) {
        $state.paused=$true; $state.phase='recovery'; $state.reason='switch_interrupted'
        Write-DeploymentJson $statePath $state
        Restore-BackendTransaction $settings $journal
    }
    if (Test-Path -LiteralPath (Join-Path $AgentHome 'maintenance.json')) {
        $state.paused=$true; $state.phase='recovery'; $state.reason='db_interrupted'
        # An explicit new owner approval can retry the idempotent operation; no DB rollback.
    }
    Add-Type -AssemblyName System.Security
    $plain=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes((Join-Path $AgentHome 'github-token.dpapi')),$null,[Security.Cryptography.DataProtectionScope]::LocalMachine)
    try { $token=[Text.Encoding]::UTF8.GetString($plain) } finally { [Array]::Clear($plain,0,$plain.Length) }
    $stage='poll'
    foreach ($summary in @(Get-NewHostRuns $settings ([long]$state.lastRun) $token | Sort-Object {[long]$_.id})) {
        $run=Invoke-DeploymentApi $settings.repository "actions/runs/$($summary.id)" $token
        if ($run.actor.login -ine $settings.owner -or $run.triggering_actor.login -ine $settings.owner) { continue }
        $processing=[long]$run.id
        Assert-HostApproval $run $settings
        $artifacts=Invoke-DeploymentApi $settings.repository "actions/runs/$($run.id)/artifacts?per_page=100" $token
        $artifact=@($artifacts.artifacts | Where-Object name -CEQ "host-request-$($run.id)")
        if ($artifact.Count -ne 1) { throw 'AUTO_REQUEST_ARTIFACT' }
        $folder=Join-Path $AgentHome ('inbox/'+$run.id+'-'+[guid]::NewGuid().ToString('N'))
        $null=New-Item -ItemType Directory -Path $folder
        $zip=Join-Path $folder 'request.zip'
        Save-DeploymentArtifact $settings.repository $artifact[0] $token $zip
        $content=Join-Path $folder 'content'
        Expand-DeploymentArchive $zip $content
        $path=Join-Path $content 'request.json'
        if ((Get-Item -LiteralPath $path).Length -gt 65536) { throw 'AUTO_REQUEST_SIZE' }
        $request=Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
        Assert-HostOperation $request
        if ([string]$request.approvalRun -cne [string]$run.id) { throw 'AUTO_REQUEST_IDENTITY' }
        if ($request.hostId -cne $settings.hostId) { $state.lastRun=[long]$run.id; continue }
        switch ($request.action) {
            {$_ -in @('deploy','register')} {
                Verify-Source $request
                $state.pending=[pscustomobject]@{request=$request;directory=$content}
                $state.phase='queued'; $state.reason=''
            }
            pause { $state.paused=$true; $state.phase='paused' }
            resume {
                # Clearing an interrupted DB operation requires a NEW deploy/register
                # approval so the owner reviews what will be retried.
                if (Test-Path -LiteralPath (Join-Path $AgentHome 'maintenance.json')) {
                    $old=Get-Content -LiteralPath (Join-Path $AgentHome 'maintenance.json') -Raw | ConvertFrom-Json
                    if ($null -eq $state.pending -or [long]$state.pending.request.approvalRun -le [long]$old.approvalRun) { throw 'AUTO_REAPPROVAL_REQUIRED' }
                    [IO.File]::Move((Join-Path $AgentHome 'maintenance.json'),(Join-Path $AgentHome ("maintenance-recovered-"+[guid]::NewGuid().ToString('N')+'.json')))
                }
                $state.paused=$false; $state.reason=''; $state.phase='idle'
            }
            cancel { $state.pending=$null; $state.phase='idle' }
            status { }
        }
        $state.lastRun=[long]$run.id; $processing=0L
        Write-DeploymentJson $statePath $state
    }
    $state.lastPoll=[DateTimeOffset]::UtcNow.ToString('o')
    if ($null -ne $state.pending -and (Test-DeploymentDue (ConvertTo-BackendOperation $state.pending.request) $state.paused)) {
        $stage='install'; $request=$state.pending.request
        Verify-Source $request
        if ($request.action -eq 'register') {
            $installed=if ($null -ne $state.installed) {$state.installed.commit} else {$settings.initialCommit}
            if ($installed -cne $request.commit) { throw 'AUTO_REGISTER_VERSION' }
        }
        $state.phase='installing'; $state.reason=''; Report-Host
        $completed=Join-Path $AgentHome "completed-$($request.approvalRun).json"
        if (Test-Path -LiteralPath $completed) { $result=Get-Content -LiteralPath $completed -Raw | ConvertFrom-Json }
        else {
            if (!(Test-HostIdentity $settings $state)) { throw 'AUTO_RUNNING_VERSION' }
            $result=Invoke-PublicBackendInstall $settings (ConvertTo-BackendOperation $request) $state.pending.directory $AgentHome -Operation $request -StillApproved {
                $newer=@(Get-NewHostRuns $settings ([long]$state.lastRun) $token | Where-Object { $_.actor.login -ieq $settings.owner -and $_.triggering_actor.login -ieq $settings.owner })
                return $newer.Count -eq 0
            }
        }
        if ($result.status -in @('deployed','registered')) {
            if ($result.status -eq 'deployed') {
                if (!(Test-HostIdentity $settings ([pscustomobject]@{installed=$result}))) {throw 'AUTO_RUNNING_VERSION'}
                $state.installed=$result
            }
            $state.pending=$null; $state.lastFailure=$null; $state.phase=if ($result.status -eq 'deployed') {'healthy'} else {'registered'}
            $state.lastStatus='Approved operation completed; health and preservation checks passed.'
        } else { $state.phase='queued'; $state.lastStatus='Deferred until its window or newer approval is processed.' }
    }
    # A heartbeat reports actual local health, not just whether the last install passed.
    if (!(Test-HostIdentity $settings $state)) { $state.phase='offline'; $state.reason='identity_changed' }
    elseif (!(Test-BackendHealth $settings.root)) { $state.phase='offline'; $state.reason='health_failed' }
    else {
        if ($state.phase -eq 'offline') { $state.phase='healthy'; $state.reason='' }
        if ($state.paused -and $state.phase -ne 'recovery') { $state.phase='paused' }
        elseif ($null -ne $state.pending -and !$state.paused) { $state.phase='queued' }
    }
    Report-Host
} catch {
    if ($null -ne $state) {
        $transient=$_.Exception -is [Net.WebException] -or $_.Exception -is [Net.Http.HttpRequestException] -or $_.Exception -is [Threading.Tasks.TaskCanceledException]
        if (!$transient -or $stage -eq 'install') {
            $state.paused=$true; $state.phase='failed'; $state.reason='operation_failed'
            if ($_.Exception.Message -cmatch '^AUTO_([A-Z_]{1,20})$') {$state.reason=$Matches[1].ToLowerInvariant()}
            if ($processing -gt [long]$state.lastRun) { $state.lastRun=$processing }
        } else {
            # A failed poll must not publish a newly timestamped "healthy" observation
            # without the normal end-of-poll health/identity checks.
            $state.phase='offline'; $state.reason='poll_unavailable'
        }
        $state.lastFailure=[DateTimeOffset]::UtcNow.ToString('o')
        $state.lastStatus="Host operation did not complete at $stage. $($state.reason). Current service and protected evidence retained."
        if ($token) { Report-Host } else { Write-DeploymentJson $statePath $state }
    }
    Write-Output 'Host operation incomplete; inspect Control Room and protected local evidence.'
    exit 1
} finally { $token=$null; $lock.Dispose() }
