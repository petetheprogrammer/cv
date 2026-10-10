[CmdletBinding()]
param([string]$Results='artifacts/verification/host-agent')
. "$PSScriptRoot/HostOperations.Common.ps1"
$resultsRoot=[IO.Path]::GetFullPath($Results)
$fixture=Join-Path $resultsRoot ([guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $fixture -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Invoke-HostAgent.ps1') -Destination $fixture
$fake=@'
. '__COMMON__'
$scenario=Get-Content -LiteralPath "$PSScriptRoot/scenario.json" -Raw | ConvertFrom-Json
function Get-NewHostRuns($Settings,$LastRun,$Token) {
    if ($scenario.mode -eq 'network') {throw [Net.WebException]::new('offline')}
    return @($scenario.runs | Where-Object {[long]$_.id -gt $LastRun})
}
function Invoke-DeploymentApi($Repository,$Resource,$Token) {
    if ($Resource -match '^actions/runs/([0-9]+)/artifacts') {return @{artifacts=@(@{name="host-request-$($Matches[1])"})}}
    if ($Resource -eq 'actions/runs/100') {return $scenario.verification}
    if ($Resource -eq 'actions/runs/100/jobs?per_page=100') {return @{jobs=$scenario.jobs}}
    $run=@($scenario.runs | Where-Object {$Resource -eq "actions/runs/$($_.id)"})
    if ($run.Count -eq 1) {return $run[0]}
    throw 'Unexpected fixture API.'
}
function Save-DeploymentArtifact($Repository,$Artifact,$Token,$Destination) {Copy-Item -LiteralPath "$PSScriptRoot/request.zip" -Destination $Destination}
function Invoke-PublicBackendInstall($Settings,$Request,$RequestDirectory,$AgentHome,$StillApproved,$Operation) {
    [IO.File]::WriteAllText((Join-Path $AgentHome 'installed-called'),$Operation.action)
    if ($scenario.mode -eq 'install-failure') {throw 'AUTO_FIXTURE'}
    $status=if ($Operation.action -eq 'register') {'registered'} else {'deployed'}
    return [pscustomobject]@{status=$status;commit=$Request.commit;candidate=(Join-Path $PSScriptRoot 'Apollo.Server.exe')}
}
function Test-BackendHealth($Root) {return $scenario.mode -ne 'unhealthy'}
function Restore-HostRehearsal($Settings,$AgentHome) {}
function Test-HostIdentity($Settings,$State) {
    if ($scenario.mode -eq 'completed') {return $null -ne $State.installed}
    return $scenario.mode -ne 'identity-changed'
}
function Publish-HostReport($Settings,$State,$Token) {
    if ($scenario.mode -eq 'report-failure') {throw 'offline'}
    Write-DeploymentJson (Join-Path $Settings.root 'report.json') @{phase=$State.phase;paused=$State.paused}
}
function Restore-BackendTransaction($Settings,$JournalPath) {
    [IO.File]::WriteAllText((Join-Path $Settings.root 'recovered'),'true')
    [IO.File]::Delete($JournalPath)
}
'@
[IO.File]::WriteAllText((Join-Path $fixture 'Host.Common.ps1'),'# inert adapter loaded by Maintenance.Common')
[IO.File]::WriteAllText((Join-Path $fixture 'Maintenance.Common.ps1'),$fake.Replace('__COMMON__',(Join-Path $PSScriptRoot 'HostOperations.Common.ps1').Replace("'","''")))
[IO.File]::WriteAllText((Join-Path $fixture 'Apollo.Server.exe'),'inert bytes')
[IO.File]::WriteAllText((Join-Path $fixture 'Apollo.Server.dll'),'inert bytes')
function RunFixture([string]$Mode,[string]$Action='deploy',[bool]$Paused=$false) {
    $homePath=Join-Path $fixture ([guid]::NewGuid().ToString('N'))
    $null=New-Item -ItemType Directory -Path (Join-Path $homePath 'inbox')
    Write-DeploymentJson (Join-Path $homePath 'settings.json') @{schema=2;repository='owner/repo';owner='owner';hostId='primary';initialCommit=('a'*40);root=$homePath;acceptAfter='2026-10-01T00:00:00Z'}
    Write-DeploymentJson (Join-Path $homePath 'state.json') @{
        schema=2;paused=$Paused;pending=$null;lastRun=0;installed=$null;lastPoll=$null;lastFailure=$null;lastStatus='fixture';phase='idle';reason=''
        report=@{id=$null;commit=$null;at=$null;description=$null;error=$null}
    }
    $request=@{schema=2;action=$Action;approvalRun='200';hostId='primary';commit=('a'*40);verificationRun='100'
        timing='now';notBefore='';windowStart='02:00';windowEnd='03:00';timeZone='Eastern Standard Time';days=@('Saturday')
        allowAdditiveSchema=$false;packages=@()}
    if ($Action -eq 'register') { $request.packages=@([Convert]::ToBase64String([Text.Encoding]::ASCII.GetBytes("APKG1"+[char]0+('a'*100)))) }
    if ($Mode -eq 'future') {$request.timing='at';$request.notBefore=[DateTimeOffset]::UtcNow.AddDays(1).ToString('yyyy-MM-ddTHH:mm:ssZ')}
    if ($Mode -eq 'other-host') {$request.hostId='standby'}
    $run=@{id=200;head_sha=('a'*40);path='.github/workflows/host-operations.yml';event='workflow_dispatch';head_branch='main';head_repository=@{full_name='owner/repo'};actor=@{login='owner'};triggering_actor=@{login='owner'};status='completed';conclusion='success';created_at='2026-10-10T12:00:00Z'}
    $verification=@{id=100;head_sha=('a'*40);path='.github/workflows/verify.yml';event='push';head_branch='main';head_repository=@{full_name='owner/repo'};status='completed';conclusion='success'}
    $jobs=@('Windows desktop and Python','Backend and PostgreSQL migrations','Desktop and backend compatibility','Release gate') | ForEach-Object {@{name=$_;conclusion='success'}}
    Write-DeploymentJson (Join-Path $fixture 'scenario.json') @{mode=$Mode;runs=@($run);verification=$verification;jobs=@($jobs)}
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zipPath=Join-Path $fixture 'request.zip'
    if (Test-Path -LiteralPath $zipPath) {[IO.File]::Delete($zipPath)}
    $zip=[IO.Compression.ZipFile]::Open($zipPath,[IO.Compression.ZipArchiveMode]::Create)
    try {$entry=$zip.CreateEntry('request.json');$writer=[IO.StreamWriter]::new($entry.Open());try {$writer.Write(($request | ConvertTo-Json -Depth 10))} finally {$writer.Dispose()}} finally {$zip.Dispose()}
    Add-Type -AssemblyName System.Security
    [IO.File]::WriteAllBytes((Join-Path $homePath 'github-token.dpapi'),[Security.Cryptography.ProtectedData]::Protect([Text.Encoding]::UTF8.GetBytes('inert-test'),$null,[Security.Cryptography.DataProtectionScope]::LocalMachine))
    if ($Mode -eq 'recovery') {[IO.File]::WriteAllText((Join-Path $homePath 'transaction.json'),'{}');[IO.File]::Delete((Join-Path $homePath 'github-token.dpapi'))}
    if ($Mode -eq 'db-recovery') {Write-DeploymentJson (Join-Path $homePath 'maintenance.json') @{approvalRun='199'}}
    if ($Mode -eq 'completed') {Write-DeploymentJson (Join-Path $homePath 'completed-200.json') @{status='deployed';commit=('a'*40);candidate=(Join-Path $fixture 'Apollo.Server.exe')}}
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $fixture 'Invoke-HostAgent.ps1') -AgentHome $homePath *> (Join-Path $homePath 'output.log')
    return @{exit=$LASTEXITCODE;home=$homePath;state=(Get-Content -LiteralPath (Join-Path $homePath 'state.json') -Raw | ConvertFrom-Json)}
}
$passed=0
function Require([bool]$Value) {if (!$Value) {throw 'Host agent fixture assertion failed; inspect protected local test artifacts.'}}
foreach ($mode in @('future','other-host','success','install-failure','report-failure','network','unhealthy','identity-changed','recovery','db-recovery','completed')) {
    $r=RunFixture $mode
    switch ($mode) {
        future {Require ($r.exit -eq 0 -and $r.state.phase -eq 'queued' -and $null -eq $r.state.installed)}
        other-host {Require ($r.exit -eq 0 -and $null -eq $r.state.pending -and $null -eq $r.state.installed)}
        success {Require ($r.exit -eq 0 -and $r.state.installed.commit -ceq ('a'*40) -and $null -eq $r.state.pending -and !$r.state.paused)}
        install-failure {Require ($r.exit -eq 1 -and $r.state.paused -and $null -eq $r.state.installed)}
        report-failure {Require ($r.exit -eq 0 -and !$r.state.paused -and $r.state.installed.commit -ceq ('a'*40))}
        network {Require ($r.exit -eq 1 -and !$r.state.paused -and $null -eq $r.state.installed)}
        unhealthy {Require ($r.exit -eq 0 -and $r.state.phase -eq 'offline')}
        identity-changed {Require ($r.exit -eq 1 -and $r.state.paused -and $null -eq $r.state.installed)}
        recovery {Require ($r.exit -eq 1 -and $r.state.paused -and (Test-Path -LiteralPath (Join-Path $r.home 'recovered')))}
        db-recovery {Require ($r.exit -eq 0 -and $r.state.paused -and $null -eq $r.state.installed)}
        completed {Require ($r.exit -eq 0 -and $null -ne $r.state.installed -and !(Test-Path -LiteralPath (Join-Path $r.home 'installed-called')))}
    }
    $passed++; Write-Output "PASS: Real host agent / $mode"
}
$r=RunFixture 'success' 'deploy' $true
Require ($r.exit -eq 0 -and $r.state.paused -and $null -eq $r.state.installed)
$passed++
$r=RunFixture 'success' 'register'
Require ($r.exit -eq 0 -and $r.state.phase -eq 'registered' -and $null -eq $r.state.installed -and $null -eq $r.state.pending)
$passed++
foreach ($mode in @('network','unhealthy')) {
    $r=RunFixture $mode
    $scenario=Get-Content -LiteralPath (Join-Path $fixture 'scenario.json') -Raw | ConvertFrom-Json
    $scenario.mode='success'; $scenario.runs=@()
    Write-DeploymentJson (Join-Path $fixture 'scenario.json') $scenario
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $fixture 'Invoke-HostAgent.ps1') -AgentHome $r.home *> (Join-Path $r.home 'recovery-poll.log')
    $observed=Get-Content -LiteralPath (Join-Path $r.home 'state.json') -Raw | ConvertFrom-Json
    Require ($LASTEXITCODE -eq 0 -and $observed.phase -eq 'healthy' -and $observed.reason -eq '' -and !$observed.paused)
    $passed++; Write-Output "PASS: Real host agent / recovered $mode"
}
Write-DeploymentJson (Join-Path $resultsRoot 'summary.json') @{passed=$passed;liveHostContacted=$false}
Write-Output "$passed host agent tests passed with inert transport and service adapters."
$global:LASTEXITCODE=0
