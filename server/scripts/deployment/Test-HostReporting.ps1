[CmdletBinding()]
param()
. "$PSScriptRoot/Desktop.Common.ps1"
$script:passed=0
function Require([bool]$Value) { if (!$Value) { throw 'Reporting regression assertion failed.' } }
function Check([string]$Name,[scriptblock]$Body) { & $Body; $script:passed++; Write-Output "PASS: $Name" }
function Reject([scriptblock]$Body) { $failed=$false; try { & $Body } catch { $failed=$true }; Require $failed }
$capacity='{"message":"Validation Failed","errors":[{"resource":"DeploymentStatus","code":"custom","message":"This deployment has reached the maximum number of statuses."}]}'

# Exercise the real WebException handling without a socket, credentials or services.
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Net;
using System.Text;
public sealed class ApolloReportResponseFixture : WebResponse {
    public HttpStatusCode StatusCode { get; private set; }
    private readonly string body;
    public ApolloReportResponseFixture(int status, string body) {
        StatusCode=(HttpStatusCode)status; this.body=body;
    }
    public override Stream GetResponseStream() { return new MemoryStream(Encoding.UTF8.GetBytes(body)); }
}
'@

Check 'Only the exact deployment status capacity response permits rotation' {
    Require (Test-ReportCapacityResponse 422 $capacity)
    foreach ($status in @(401,403,404,429,500)) { Require (!(Test-ReportCapacityResponse $status $capacity)) }
    foreach ($body in @('','not-json','{}','[]',('x'*4097),
        $capacity.Replace('DeploymentStatus','Deployment'),
        $capacity.Replace('This deployment has reached the maximum number of statuses.','description is too long'),
        '{"errors":[{"resource":"DeploymentStatus","message":"This deployment has reached the maximum number of statuses."},{"resource":"DeploymentStatus","message":"another validation error"}]}')) {
        Require (!(Test-ReportCapacityResponse 422 $body))
    }
}
Check 'HTTP transport recognizes capacity via error details or bounded response stream' {
    foreach ($details in @($false,$true)) {
        function Invoke-RestMethod {
            [CmdletBinding()]param($Method,$Uri,$Headers,$Body,$ContentType,$MaximumRedirection,$TimeoutSec,$UserAgent)
            $response=[ApolloReportResponseFixture]::new(422,$capacity)
            $exception=[Net.WebException]::new('fixture',$null,[Net.WebExceptionStatus]::ProtocolError,$response)
            $record=[Management.Automation.ErrorRecord]::new($exception,'fixture',[Management.Automation.ErrorCategory]::InvalidOperation,$null)
            if ($details) { $record.ErrorDetails=[Management.Automation.ErrorDetails]::new($capacity) }
            $PSCmdlet.ThrowTerminatingError($record)
        }
        $message=''
        try { Invoke-HostWriteApi 'owner/repo' 'deployments/10/statuses' 'inert' @{} } catch { $message=$_.Exception.Message }
        Require ($message -ceq 'AUTO_REPORT_CAPACITY')
        $message=''
        try { Invoke-HostWriteApi 'owner/repo' 'deployments' 'inert' @{} } catch { $message=$_.Exception.Message }
        Require ($message -ceq 'fixture')
    }
}
Check 'Other HTTP failures and oversized response bodies keep their original failure' {
    foreach ($scenario in @(@{status=403;body=$capacity},@{status=422;body='{}'},@{status=422;body=('x'*4097)})) {
        function Invoke-RestMethod {
            param($Method,$Uri,$Headers,$Body,$ContentType,$MaximumRedirection,$TimeoutSec,$UserAgent)
            throw [Net.WebException]::new('unchanged',$null,[Net.WebExceptionStatus]::ProtocolError,
                [ApolloReportResponseFixture]::new($scenario.status,$scenario.body))
        }
        $message=''
        try { Invoke-HostWriteApi 'owner/repo' 'deployments/10/statuses' 'inert' @{} } catch { $message=$_.Exception.Message }
        Require ($message -ceq 'unchanged')
    }
}

function State([bool]$Desktop) {
    $state=[pscustomobject]@{paused=$true;pending=@{request=@{commit=('b'*40);approvalRun=40L}}
        phase='queued';lastRun=30L;lastFailure='2026-10-11T12:00:00Z';reason='';installed=$null
        report=[pscustomobject]@{id=10L;commit=('a'*40);at='2026-10-10T00:00:00Z';description='old';error='report_unavailable'}}
    if ($Desktop) { $state | Add-Member published @{commit=('a'*40);version='0.4.1'} }
    return $state
}
function RunReporter([bool]$Desktop,$State) {
    $settings=[pscustomobject]@{repository='owner/repo';hostId='primary';initialCommit=('a'*40)}
    if ($Desktop) { Publish-DesktopReport $settings $State 'inert' }
    else { Publish-HostReport $settings $State 'inert' }
}
function NonReportState($State) { $State | Select-Object * -ExcludeProperty report | ConvertTo-Json -Depth 20 -Compress }

foreach ($desktop in @($false,$true)) {
    $label=if ($desktop) {'Desktop'} else {'Backend'}
    Check "$label rotates a full observation once, preserves controls and throttles the next heartbeat" {
        $script:writes=@();$state=State $desktop;$before=NonReportState $state
        function Invoke-HostWriteApi($Repository,$Resource,$Token,$Body) {
            $script:writes+=@{resource=$Resource;body=$Body}
            if ($Resource -eq 'deployments/10/statuses') { throw 'AUTO_REPORT_CAPACITY' }
            if ($Resource -eq 'deployments') { return @{sha=('a'*40);id=20L} }
            Require ($Resource -ceq 'deployments/20/statuses')
            return @{}
        }
        RunReporter $desktop $state
        Require ($script:writes.Count -eq 3 -and $state.report.id -eq 20 -and $null -eq $state.report.error)
        Require ($before -ceq (NonReportState $state))
        Require ([DateTimeOffset]::Parse($state.report.at) -gt [DateTimeOffset]::UtcNow.AddMinutes(-1))
        $created=$script:writes[1].body
        $task=if ($desktop) {'apollo:desktop'} else {'apollo:host'}
        $environment=if ($desktop) {'apollo-desktop-primary'} else {'apollo-primary'}
        $schema=if ($desktop) {1} else {2}
        Require ($created.task -ceq $task -and $created.environment -ceq $environment -and $created.payload.schema -eq $schema)
        Require ($created.ref -ceq ('a'*40) -and !$created.auto_merge -and $created.required_contexts.Count -eq 0)
        Require (!$script:writes[2].body.auto_inactive -and $script:writes[2].body.state -ceq 'pending')
        RunReporter $desktop $state
        Require ($script:writes.Count -eq 3)
    }
    Check "$label never rotates an uncertain or unrelated reporting failure" {
        foreach ($failure in @('AUTO_REPORT_ENDPOINT','unrelated_422','permission_denied','timeout')) {
            $script:writes=@();$state=State $desktop;$before=$state | ConvertTo-Json -Depth 20 -Compress
            function Invoke-HostWriteApi($Repository,$Resource,$Token,$Body) {
                $script:writes+=$Resource;throw $failure
            }
            Reject { RunReporter $desktop $state }
            Require ($script:writes.Count -eq 1 -and ($state | ConvertTo-Json -Depth 20 -Compress) -ceq $before)
        }
    }
    Check "$label retains the new record after a failed status write without claiming freshness" {
        $script:writes=@();$state=State $desktop;$before=NonReportState $state
        function Invoke-HostWriteApi($Repository,$Resource,$Token,$Body) {
            $script:writes+=$Resource
            if ($Resource -eq 'deployments/10/statuses') { throw 'AUTO_REPORT_CAPACITY' }
            if ($Resource -eq 'deployments') { return @{sha=('a'*40);id=20L} }
            throw 'timeout'
        }
        Reject { RunReporter $desktop $state }
        Require ($script:writes.Count -eq 3 -and $state.report.id -eq 20 -and $null -eq $state.report.at -and $null -eq $state.report.description)
        Require ($state.report.error -ceq 'report_unavailable' -and $before -ceq (NonReportState $state))
        function Invoke-HostWriteApi($Repository,$Resource,$Token,$Body) {
            $script:writes+=$Resource; Require ($Resource -ceq 'deployments/20/statuses');return @{}
        }
        RunReporter $desktop $state
        Require ($script:writes.Count -eq 4 -and $null -ne $state.report.at -and $null -eq $state.report.error)
    }
    Check "$label bounds repeated capacity failures and rejects wrong replacement identity" {
        foreach ($mode in @('full-again','wrong-commit','invalid-id','create-timeout')) {
            $script:writes=@();$state=State $desktop;$before=NonReportState $state
            function Invoke-HostWriteApi($Repository,$Resource,$Token,$Body) {
                $script:writes+=$Resource
                if ($Resource -eq 'deployments') {
                    if ($mode -eq 'create-timeout') { throw 'timeout' }
                    return @{sha=$(if ($mode -eq 'wrong-commit') {'b'*40} else {'a'*40});id=$(if ($mode -eq 'invalid-id') {'bad'} else {20L})}
                }
                throw 'AUTO_REPORT_CAPACITY'
            }
            Reject { RunReporter $desktop $state }
            Require ($script:writes.Count -le 3 -and @($script:writes | Where-Object {$_ -eq 'deployments'}).Count -eq 1)
            Require ($before -ceq (NonReportState $state))
            if ($mode -eq 'full-again') { Require ($null -eq $state.report.at -and $state.report.id -eq 20) }
            else { Require ($state.report.id -eq 10 -and $state.report.at -ceq '2026-10-10T00:00:00Z') }
        }
    }
}
Write-Output "$script:passed reporting regression checks passed; no network or host mutations occurred."
