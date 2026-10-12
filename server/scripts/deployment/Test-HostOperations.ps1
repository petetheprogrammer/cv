[CmdletBinding()]
param()
. "$PSScriptRoot/HostOperations.Common.ps1"
$script:passed=0
function Check([string]$Name,[scriptblock]$Body) { & $Body; $script:passed++; Write-Output "PASS: $Name" }
function Require([bool]$Value) { if (!$Value) { throw 'Assertion failed.' } }
function Reject([scriptblock]$Body) { $failed=$false; try { & $Body } catch {$failed=$true}; Require $failed }
function Request {
    [pscustomobject]@{schema=2;hostId='primary';action='deploy';approvalRun='200';commit=('a'*40);verificationRun='100'
        timing='window';notBefore='';windowStart='02:00';windowEnd='03:00';timeZone='Eastern Standard Time'
        days=@('Saturday');allowAdditiveSchema=$false;packages=@()}
}
Check 'Version two approval retains scheduling and pause gates' {
    $r=Request; Assert-HostOperation $r
    Require (Test-DeploymentDue (ConvertTo-BackendOperation $r) $false ([DateTimeOffset]'2026-10-10T06:30:00Z'))
    Require (!(Test-DeploymentDue (ConvertTo-BackendOperation $r) $true ([DateTimeOffset]'2026-10-10T06:30:00Z')))
}
Check 'Unknown action, host, unsigned bytes and schema coercion are rejected' {
    $r=Request; $r.action='shell'; Reject {Assert-HostOperation $r}
    $r=Request; $r.hostId='../host'; Reject {Assert-HostOperation $r}
    $r=Request; $r.packages=@('AAAA'); Reject {Assert-HostOperation $r}
    $r=Request; $r.allowAdditiveSchema='true'; Reject {Assert-HostOperation $r}
}
Check 'Registration needs packages and cannot request migration' {
    $r=Request; $r.action='register'; Reject {Assert-HostOperation $r}
}
Check 'Legacy approval workflow cannot control version two agent' {
    $settings=[pscustomobject]@{repository='owner/repo';owner='owner'}
    $run=[pscustomobject]@{path='.github/workflows/backend-deployment.yml';event='workflow_dispatch';head_branch='main'
        head_repository=@{full_name='owner/repo'};actor=@{login='owner'};triggering_actor=@{login='owner'};status='completed';conclusion='success'}
    Reject {Assert-HostApproval $run $settings}
    $run.path='.github/workflows/host-operations.yml'; Assert-HostApproval $run $settings
    $run.triggering_actor.login='other'; Reject {Assert-HostApproval $run $settings}
}
Check 'Host checks require the cross-platform compatibility job too' {
    $run=[pscustomobject]@{path='.github/workflows/verify.yml';event='push';head_branch='main';head_sha=('a'*40)
        head_repository=@{full_name='owner/repo'};status='completed';conclusion='success'}
    $jobs=@('Windows desktop and Python','Backend and PostgreSQL migrations','Release gate') | ForEach-Object {[pscustomobject]@{name=$_;conclusion='success'}}
    Reject {Assert-HostVerification $run $jobs ([pscustomobject]@{repository='owner/repo'}) ('a'*40)}
    $jobs+= [pscustomobject]@{name='Desktop and backend compatibility';conclusion='success'}
    Assert-HostVerification $run $jobs ([pscustomobject]@{repository='owner/repo'}) ('a'*40)
}
Check 'Report is bounded and contains no private state' {
    $state=[pscustomobject]@{paused=$true;pending=@{request=@{commit=('b'*40)}}
        phase='installing';lastRun=99999999999L;lastFailure='2026-10-10T18:17:22.8786342+00:00'
        reason='operation_failed';privateKey='secret';installed=@{backup='private-path'}}
    $json=Get-HostReportDescription $state
    Require ($json.Length -le 140)
    Require (!$json.Contains('secret') -and !$json.Contains('private-path'))
    $parsed=$json | ConvertFrom-Json
    Require ($parsed[0] -eq 2 -and $parsed[1] -eq $true -and $parsed[2] -ceq ('b'*40) -and $parsed.Count -eq 7)
}
Check 'Reporter throttles stable state and never writes source or dispatches workflows' {
    $script:writes=@()
    function Invoke-HostWriteApi($Repository,$Resource,$Token,$Body) {
        $script:writes+=@{resource=$Resource;body=$Body}
        if ($Resource -eq 'deployments') {return @{sha=('a'*40);id=20}}
        return @{}
    }
    $settings=[pscustomobject]@{repository='owner/repo';hostId='primary';initialCommit=('a'*40)}
    $state=[pscustomobject]@{paused=$true;pending=$null;phase='paused';lastRun=0;lastFailure=$null;reason='';installed=$null
        report=[pscustomobject]@{id=$null;commit=$null;description=$null;at=$null;error=$null}}
    Publish-HostReport $settings $state 'test-token'
    Publish-HostReport $settings $state 'test-token'
    Require ($script:writes.Count -eq 2)
    Require ($script:writes[0].resource -eq 'deployments' -and $script:writes[1].resource -eq 'deployments/20/statuses')
    $state.paused=$false; $state.phase='idle'
    Publish-HostReport $settings $state 'test-token'
    Require ($script:writes.Count -eq 3)
}
Write-Output "$script:passed host operation checks passed; no real GitHub or host service was used."
& "$PSScriptRoot/Test-HostReporting.ps1"
