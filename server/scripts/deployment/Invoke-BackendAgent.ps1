[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$AgentHome, [switch]$Status)
. "$PSScriptRoot/Host.Common.ps1"
Add-Type -AssemblyName System.Net.Http
$AgentHome = Assert-LocalDeploymentPath $AgentHome
$statePath = Join-Path $AgentHome 'state.json'
if ($Status) { Get-Content -LiteralPath $statePath; exit 0 }
# An exclusive file handle also protects manual runs; it is released on a crash.
try { $lock = [IO.File]::Open((Join-Path $AgentHome 'agent.lock'), 'OpenOrCreate', 'ReadWrite', 'None') }
catch [IO.IOException] { exit 0 }
$state = $null; $token = $null; $stage = 'startup'; $processingRun = 0L
try {
    $settings = Get-Content -LiteralPath (Join-Path $AgentHome 'settings.json') -Raw | ConvertFrom-Json
    $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
    $journal = Join-Path $AgentHome 'transaction.json'
    if (Test-Path -LiteralPath $journal) {
        # Recovery needs no GitHub/network credential and takes priority over timing.
        $state.paused = $true
        Write-DeploymentJson $statePath $state
        Restore-BackendTransaction $settings $journal
        $state.lastStatus = 'Recovered interrupted deployment; paused for owner review.'
        Write-DeploymentJson $statePath $state
        exit 1
    }
    Add-Type -AssemblyName System.Security
    $protected = [IO.File]::ReadAllBytes((Join-Path $AgentHome 'github-token.dpapi'))
    $plain = [Security.Cryptography.ProtectedData]::Unprotect($protected, $null, [Security.Cryptography.DataProtectionScope]::LocalMachine)
    try { $token = [Text.Encoding]::UTF8.GetString($plain) }
    finally { [Array]::Clear($plain,0,$plain.Length) }
    $stage = 'poll'
    $newRuns = @(Get-NewBackendRuns $settings ([long]$state.lastRun) $token | Sort-Object {[long]$_.id})
    foreach ($runSummary in $newRuns) {
        $run = Invoke-DeploymentApi $settings.repository "actions/runs/$($runSummary.id)" $token
        # A skipped job from a non-owner dispatch must never control this host.
        if ($run.actor.login -ine $settings.owner -or $run.triggering_actor.login -ine $settings.owner) { continue }
        $stage = 'validate-owner-request'; $processingRun = [long]$run.id
        Assert-ApprovalRun $run $settings.repository $settings.owner
        $artifacts = Invoke-DeploymentApi $settings.repository "actions/runs/$($run.id)/artifacts?per_page=100" $token
        $artifact = @($artifacts.artifacts | Where-Object name -CEQ "backend-request-$($run.id)")
        if ($artifact.Count -ne 1) { throw 'Expected one owner-approved request artifact.' }
        $folder = Join-Path $AgentHome ('inbox/' + $run.id + '-' + [guid]::NewGuid().ToString('N'))
        $null = New-Item -ItemType Directory -Path $folder
        $zip = Join-Path $folder 'request.zip'
        Save-DeploymentArtifact $settings.repository $artifact[0] $token $zip
        $unpacked = Join-Path $folder 'content'
        Expand-DeploymentArchive $zip $unpacked
        $requestFile = Join-Path $unpacked 'request.json'
        if ((Get-Item -LiteralPath $requestFile).Length -gt 16384) { throw 'Oversized deployment request.' }
        $request = Get-Content -LiteralPath $requestFile -Raw | ConvertFrom-Json
        Assert-DeploymentRequest $request
        if ([string]$request.approvalRun -cne [string]$run.id) { throw 'Approval identity mismatch.' }
        if ($request.action -eq 'deploy') {
                if ($request.commit -cne $run.head_sha) { throw 'Request source differs from its approved workflow.' }
                $verification = Invoke-DeploymentApi $settings.repository "actions/runs/$($request.verificationRun)" $token
                $jobs = Invoke-DeploymentApi $settings.repository "actions/runs/$($request.verificationRun)/jobs?per_page=100" $token
                Assert-VerificationRun $verification $jobs.jobs $settings.repository $request.commit
        }
        Update-DeploymentState $state $request $unpacked
        Write-DeploymentJson $statePath $state
        $processingRun = 0L
    }
    $state.lastPoll = [DateTimeOffset]::UtcNow.ToString('o')
    if ($null -ne $state.pending -and (Test-DeploymentDue $state.pending.request $state.paused)) {
        $stage = 'install'
        $request = $state.pending.request
        $completedPath = Join-Path $AgentHome "completed-$($request.approvalRun).json"
        if (Test-Path -LiteralPath $completedPath) {
            $result = Get-Content -LiteralPath $completedPath -Raw | ConvertFrom-Json
        } else {
            # Recheck immediately before use, including after a long scheduled wait.
            $approval = Invoke-DeploymentApi $settings.repository "actions/runs/$($request.approvalRun)" $token
            Assert-ApprovalRun $approval $settings.repository $settings.owner
            if ($approval.head_sha -cne $request.commit) { throw 'Approval source changed.' }
            $verification = Invoke-DeploymentApi $settings.repository "actions/runs/$($request.verificationRun)" $token
            $jobs = Invoke-DeploymentApi $settings.repository "actions/runs/$($request.verificationRun)/jobs?per_page=100" $token
            Assert-VerificationRun $verification $jobs.jobs $settings.repository $request.commit
            $state.lastStatus = 'Preparing approved application update.'
            Write-DeploymentJson $statePath $state
            $result = Invoke-PublicBackendInstall $settings $request $state.pending.directory $AgentHome -StillApproved {
                $newer = @(Get-NewBackendRuns $settings ([long]$state.lastRun) $token | Where-Object { $_.actor.login -ieq $settings.owner -and $_.triggering_actor.login -ieq $settings.owner })
                return $newer.Count -eq 0
            }
        }
        if ($result.status -eq 'deployed') {
            $state.installed = $result
            $state.pending = $null
            $state.lastStatus = 'Deployed; health, private owner routes and adjacent services verified.'
        } else { $state.lastStatus = 'Deferred because the window closed or a newer owner request arrived.' }
    }
    Write-DeploymentJson $statePath $state
} catch {
    # Detailed exceptions may contain URLs/credentials; keep only a safe status.
    if ($null -ne $state) {
        $transient = $_.Exception -is [Net.WebException] -or $_.Exception -is [Net.Http.HttpRequestException] -or $_.Exception -is [Threading.Tasks.TaskCanceledException]
        if ($transient -and $stage -ne 'install') {
            $state.lastStatus = 'GitHub unavailable; current version retained. Will retry on the next poll.'
        } else {
            $state.paused = $true
            if ($processingRun -gt [long]$state.lastRun) { $state.lastRun=$processingRun }
            $reason = if ($_.Exception.Message -cmatch '^AUTO_[A-Z_]+$') {$_.Exception.Message} else {'Local review required'}
            $state.lastStatus = "Deployment failed at $stage; installs paused. $reason."
        }
        $state.lastFailure = [DateTimeOffset]::UtcNow.ToString('o')
        Write-DeploymentJson $statePath $state
    }
    Write-Output 'Backend deployment agent did not complete. Read its local status and protected recovery evidence.'
    exit 1
} finally { $token=$null; $lock.Dispose() }
