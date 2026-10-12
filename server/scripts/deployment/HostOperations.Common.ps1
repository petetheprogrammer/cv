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

function Test-ReportCapacityResponse([int]$StatusCode, [string]$Body) {
    if ($StatusCode -ne 422 -or !$Body -or $Body.Length -gt 4096) { return $false }
    try {
        $value=$Body | ConvertFrom-Json
        $errors=@($value.errors)
        return $errors.Count -eq 1 -and $errors[0].resource -ceq 'DeploymentStatus' -and
            $errors[0].message -ceq 'This deployment has reached the maximum number of statuses.'
    } catch { return $false }
}

function Invoke-HostWriteApi([string]$Repository, [string]$Resource, [string]$Token, $Body) {
    if ($Repository -cnotmatch '^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$' -or $Resource -cnotmatch '^deployments(/[1-9][0-9]*/statuses)?$') { throw 'AUTO_REPORT_ENDPOINT' }
    $headers = @{Authorization="Bearer $Token";Accept='application/vnd.github+json';'X-GitHub-Api-Version'='2022-11-28'}
    $json = $Body | ConvertTo-Json -Depth 12 -Compress
    if ($json.Length -gt 8192) { throw 'AUTO_REPORT_SIZE' }
    try {
        return Invoke-RestMethod -Method Post -Uri "https://api.github.com/repos/$Repository/$Resource" -Headers $headers -Body ([Text.Encoding]::UTF8.GetBytes($json)) -ContentType 'application/json' -MaximumRedirection 0 -TimeoutSec 20 -UserAgent ApolloHostOperations
    } catch [Net.WebException] {
        # Only this definite rejection permits a new observation. Never interpret
        # other 422s, authentication failures or uncertain network errors as capacity.
        $failure=$_; $response=$failure.Exception.Response
        if ($Resource -cmatch '^deployments/[1-9][0-9]*/statuses$' -and $null -ne $response -and [int]$response.StatusCode -eq 422) {
            $detail=if ($null -ne $failure.ErrorDetails) {$failure.ErrorDetails.Message} else {''}
            if (!$detail) {
                try {
                    $reader=[IO.StreamReader]::new($response.GetResponseStream())
                    try {
                        $buffer=New-Object char[] 4097
                        $count=$reader.ReadBlock($buffer,0,$buffer.Length)
                        $detail=[string]::new($buffer,0,$count)
                    } finally { $reader.Dispose() }
                } catch { $detail='' }
            }
            if (Test-ReportCapacityResponse 422 $detail) { throw 'AUTO_REPORT_CAPACITY' }
        }
        throw
    }
}

function Send-DeploymentObservation([string]$Repository, $Report, [string]$Commit, [string]$Token, $DeploymentBody, $StatusBody) {
    for ($attempt=0; $attempt -lt 2; $attempt++) {
        if ($attempt -eq 1 -or !$Report.id -or $Report.commit -cne $Commit) {
            $deployment=Invoke-HostWriteApi $Repository 'deployments' $Token $DeploymentBody
            if ($deployment.sha -cne $Commit -or [string]$deployment.id -cnotmatch '^[1-9][0-9]*$') { throw 'AUTO_REPORT_IDENTITY' }
            $Report.id=[long]$deployment.id; $Report.commit=$Commit
            # A newly created record has no successful heartbeat yet. Persist its
            # identity on failure so the next poll can use it without claiming freshness.
            $Report.at=$null; $Report.description=$null
        }
        try {
            $null=Invoke-HostWriteApi $Repository "deployments/$($Report.id)/statuses" $Token $StatusBody
            return
        } catch {
            if ($attempt -ne 0 -or $_.Exception.Message -cne 'AUTO_REPORT_CAPACITY') { throw }
            # Rotate at most once per poll, retaining the full historical record.
            # This never changes pause, pending work, installed version or approval.
        }
    }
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
    $observation=@{
        ref=$commit;task='apollo:host';auto_merge=$false;required_contexts=@()
        environment=("apollo-"+$Settings.hostId);description='Apollo host observation'
        transient_environment=$false;production_environment=$true
        payload=@{schema=2;kind='apollo-host';hostId=$Settings.hostId;agentVersion=2}
    }
    $status = switch ($State.phase) {
        installing {'in_progress'}
        queued {'pending'}
        failed {'failure'}
        recovery {'error'}
        offline {'error'}
        default {'success'}
    }
    Send-DeploymentObservation $Settings.repository $State.report $commit $Token $observation @{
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
