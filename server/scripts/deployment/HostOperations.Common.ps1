# Fixed owner-approved operations; no remote shell or arbitrary script/SQL input.
. "$PSScriptRoot/Deployment.Common.ps1"

function Assert-HostOperation($Request) {
    if ($Request.schema -ne 2 -or $Request.hostId -cnotmatch '^[a-z][a-z0-9-]{0,31}$' -or
        $Request.action -cnotin @('deploy','register','pause','resume','cancel','status') -or
        [string]$Request.approvalRun -cnotmatch '^[1-9][0-9]{0,19}$') { throw 'AUTO_OPERATION_INVALID' }
    if ($Request.action -in @('deploy','register')) {
        if ($Request.allowAdditiveSchema -isnot [bool] -or $Request.packages -isnot [array] -or $Request.packages.Count -gt 3) { throw 'AUTO_OPERATION_INVALID' }
        foreach ($package in $Request.packages) {
            if ($package -isnot [string] -or $package.Length -gt 16384 -or $package -cnotmatch '^[A-Za-z0-9+/]+={0,2}$') { throw 'AUTO_PACKAGE_INVALID' }
            $bytes = [Convert]::FromBase64String($package)
            if ($bytes.Length -lt 76 -or $bytes.Length -gt 12288 -or [Text.Encoding]::ASCII.GetString($bytes,0,6) -cne ("APKG1"+[char]0)) { throw 'AUTO_PACKAGE_INVALID' }
        }
        if ($Request.action -eq 'register' -and ($Request.packages.Count -eq 0 -or $Request.allowAdditiveSchema)) { throw 'AUTO_OPERATION_INVALID' }
        $legacy = ConvertTo-BackendOperation $Request
        Assert-DeploymentRequest $legacy
    }
}

function ConvertTo-BackendOperation($Request) {
    return [pscustomobject]@{
        schema=1;action='deploy';approvalRun=$Request.approvalRun;commit=$Request.commit
        verificationRun=$Request.verificationRun;timing=$Request.timing;notBefore=$Request.notBefore
        windowStart=$Request.windowStart;windowEnd=$Request.windowEnd;timeZone=$Request.timeZone;days=@($Request.days)
    }
}

function Assert-HostApproval($Run, $Settings) {
    if ($Run.path -cne '.github/workflows/host-operations.yml' -or $Run.event -cne 'workflow_dispatch' -or
        $Run.head_branch -cne 'main' -or $Run.head_repository.full_name -ine $Settings.repository -or
        $Run.actor.login -ine $Settings.owner -or $Run.triggering_actor.login -ine $Settings.owner -or
        $Run.status -cne 'completed' -or $Run.conclusion -cne 'success') { throw 'AUTO_APPROVAL_INVALID' }
}

function Assert-HostVerification($Run, $Jobs, $Settings, [string]$Commit) {
    Assert-VerificationRun $Run $Jobs $Settings.repository $Commit
    $matches=@($Jobs | Where-Object { $_.name -ceq 'Desktop and backend compatibility' -and $_.conclusion -ceq 'success' })
    if ($matches.Count -ne 1) { throw 'AUTO_COMPATIBILITY_CHECK' }
}

function Get-NewHostRuns($Settings, [long]$LastRun, [string]$Token) {
    $runs = [Collections.Generic.List[object]]::new()
    for ($page=1; $page -le 20; $page++) {
        $response = Invoke-DeploymentApi $Settings.repository "actions/workflows/host-operations.yml/runs?event=workflow_dispatch&branch=main&status=success&per_page=100&page=$page" $Token
        foreach ($run in @($response.workflow_runs)) {
            if ([long]$run.id -gt $LastRun -and [DateTimeOffset]::Parse($run.created_at) -gt [DateTimeOffset]::Parse($Settings.acceptAfter)) { $runs.Add($run) }
        }
        if (@($response.workflow_runs).Count -lt 100 -or @($response.workflow_runs | Where-Object { [long]$_.id -le $LastRun -or [DateTimeOffset]::Parse($_.created_at) -le [DateTimeOffset]::Parse($Settings.acceptAfter) }).Count) {
            return $runs.ToArray()
        }
    }
    throw 'AUTO_OPERATION_BACKLOG'
}

function Invoke-HostWriteApi([string]$Repository, [string]$Resource, [string]$Token, $Body) {
    if ($Repository -cnotmatch '^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$' -or $Resource -cnotmatch '^deployments(/[1-9][0-9]*/statuses)?$') { throw 'AUTO_REPORT_ENDPOINT' }
    $headers = @{Authorization="Bearer $Token";Accept='application/vnd.github+json';'X-GitHub-Api-Version'='2022-11-28'}
    $json = $Body | ConvertTo-Json -Depth 12 -Compress
    if ($json.Length -gt 8192) { throw 'AUTO_REPORT_SIZE' }
    return Invoke-RestMethod -Method Post -Uri "https://api.github.com/repos/$Repository/$Resource" -Headers $headers -Body ([Text.Encoding]::UTF8.GetBytes($json)) -ContentType 'application/json' -MaximumRedirection 0 -TimeoutSec 20 -UserAgent ApolloHostOperations
}

function Get-HostReportDescription($State) {
    $pending = if ($null -ne $State.pending) { [string]$State.pending.request.commit } else { $null }
    if ($pending -and $pending -cnotmatch '^[a-f0-9]{40}$') { throw 'AUTO_REPORT_FORMAT' }
    if ($State.phase -cnotin @('idle','queued','installing','healthy','registered','paused','failed','recovery','offline') -or
        $State.reason -cnotmatch '^[a-z_]{0,20}$') { throw 'AUTO_REPORT_FORMAT' }
    $description = ConvertTo-Json -InputObject @(
        2,[bool]$State.paused,$pending,[string]$State.phase,[long]$State.lastRun,
        $(if ($State.lastFailure) { [DateTimeOffset]::Parse($State.lastFailure).ToUnixTimeSeconds() } else { $null }),
        [string]$State.reason
    ) -Compress
    if ($description.Length -gt 140) { throw 'AUTO_REPORT_SIZE' }
    return $description
}

function Publish-HostReport($Settings, $State, [string]$Token, [switch]$Force) {
    # Reports contain only commit IDs, control state and fixed codes. No paths/accounts/keys.
    $commit = if ($null -ne $State.installed) { [string]$State.installed.commit } else { [string]$Settings.initialCommit }
    if ($commit -cnotmatch '^[a-f0-9]{40}$') { throw 'AUTO_REPORT_COMMIT' }
    $description = Get-HostReportDescription $State
    $now = [DateTimeOffset]::UtcNow
    if (!$Force -and $State.report.description -ceq $description -and $State.report.commit -ceq $commit -and
        $State.report.at -and $now -lt [DateTimeOffset]::Parse($State.report.at).AddMinutes(5)) { return }
    if (!$State.report.id -or $State.report.commit -cne $commit) {
        $deployment = Invoke-HostWriteApi $Settings.repository 'deployments' $Token @{
            ref=$commit;task='apollo:host';auto_merge=$false;required_contexts=@()
            environment=("apollo-"+$Settings.hostId);description='Apollo host observation'
            transient_environment=$false;production_environment=$true
            payload=@{schema=2;kind='apollo-host';hostId=$Settings.hostId;agentVersion=2}
        }
        if ($deployment.sha -cne $commit -or [string]$deployment.id -cnotmatch '^[1-9][0-9]*$') { throw 'AUTO_REPORT_IDENTITY' }
        $State.report.id=[long]$deployment.id; $State.report.commit=$commit
    }
    $status = switch ($State.phase) {
        installing {'in_progress'}
        queued {'pending'}
        failed {'failure'}
        recovery {'error'}
        offline {'error'}
        default {'success'}
    }
    $null = Invoke-HostWriteApi $Settings.repository "deployments/$($State.report.id)/statuses" $Token @{
        state=$status;description=$description;auto_inactive=$false
    }
    $State.report.at=$now.ToString('o'); $State.report.description=$description
    $State.report.error=$null
}

function Test-HostIdentity($Settings, $State) {
    $expected=if ($null -ne $State.installed) {$State.installed} else {
        [pscustomobject]@{candidate=$Settings.initialCandidate;exeHash=$Settings.initialExeHash;dllHash=$Settings.initialDllHash}
    }
    $service=Get-CimInstance Win32_Service -Filter "Name='ApolloLicensingStaging'"
    if ($service.State -ne 'Running' -or $service.PathName -cne ('"'+$expected.candidate+'"')) { return $false }
    return ((Get-FileHash -LiteralPath $expected.candidate).Hash -ceq $expected.exeHash -and
        (Get-FileHash -LiteralPath (Join-Path (Split-Path $expected.candidate -Parent) 'Apollo.Server.dll')).Hash -ceq $expected.dllHash)
}
