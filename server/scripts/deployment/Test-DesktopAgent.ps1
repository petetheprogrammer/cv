param([string]$Results='artifacts/verification/desktop-agent')
. "$PSScriptRoot/Desktop.Common.ps1"
$fixture=[IO.Path]::GetFullPath((Join-Path $Results ([guid]::NewGuid().ToString('N'))))
$null=New-Item -ItemType Directory -Path $fixture -Force
Copy-Item -LiteralPath "$PSScriptRoot/Invoke-DesktopAgent.ps1" -Destination $fixture
$fake=@'
. '__COMMON__'
$scenario=Get-Content "$PSScriptRoot/scenario.json" -Raw | ConvertFrom-Json
function Get-NewDesktopRuns($Settings,$LastRun,$Token){
    if($scenario.mode -eq 'network'){throw [Net.WebException]::new('offline')}
    return @($scenario.runs | Where-Object {[long]$_.id -gt $LastRun})
}
function Invoke-DeploymentApi($Repository,$Resource,$Token){
    if($Resource -eq 'actions/runs/200/artifacts?per_page=100'){return @{artifacts=@(@{name='desktop-request-200'})}}
    if($Resource -eq 'actions/runs/100'){return $scenario.verification}
    if($Resource -eq 'actions/runs/100/attempts/2/jobs?per_page=100'){return @{jobs=$scenario.jobs}}
    if($Resource -eq 'actions/runs/200'){return $scenario.runs[0]}
    throw 'Unexpected fixture API.'
}
function Save-DeploymentArtifact($Repository,$Artifact,$Token,$Destination,$MaxBytes){Copy-Item "$PSScriptRoot/request.zip" $Destination}
function Assert-DesktopPublication($Directory,$Settings,$Request){
    if($scenario.mode -eq 'tampered'){throw 'DESKTOP_FILE_HASH'}
    return @{version='0.4.2';sequence=2}
}
function Invoke-DesktopPublish($Settings,$State,$AgentHome,$StillApproved){
    [IO.File]::WriteAllText((Join-Path $AgentHome 'published-called'),'inert')
    if($scenario.mode -eq 'failure'){throw 'DESKTOP_HEALTH'}
    if(!(& $StillApproved)){return $null}
    $State.pending=$null;$State.published=[pscustomobject]@{manifestSha256=('b'*64);version='0.4.2'}
    return $State.published
}
function Test-DesktopOrigin($Settings,$Hash){return $scenario.mode -ne 'unhealthy'}
function Publish-DesktopReport($Settings,$State,$Token){Write-DeploymentJson (Join-Path $Settings.fixtureRoot 'report.json') @{phase=$State.phase;paused=$State.paused}}
function Restore-DesktopSwitch($Settings,$Journal){[IO.File]::WriteAllText((Join-Path $Settings.fixtureRoot 'recovered'),'inert');[IO.File]::Delete($Journal)}
'@
[IO.File]::WriteAllText((Join-Path $fixture 'Desktop.Common.ps1'),$fake.Replace('__COMMON__',"$PSScriptRoot/Desktop.Common.ps1".Replace("'","''")))
function RunFixture([string]$Mode,[string]$Action='publish',[bool]$Paused=$false){
    $homePath=Join-Path $fixture ([guid]::NewGuid().ToString('N'))
    $null=New-Item -ItemType Directory -Path (Join-Path $homePath 'inbox')
    $tokenFile=Join-Path $homePath 'token.dpapi'
    Write-DeploymentJson (Join-Path $homePath 'settings.json') @{schema=1;repository='owner/repo';owner='owner';hostId='primary';fixtureRoot=$homePath;tokenFile=$tokenFile}
    $published=@{manifestSha256=('a'*64);version='0.4.1'}
    Write-DeploymentJson (Join-Path $homePath 'state.json') @{schema=1;paused=$Paused;pending=$null;lastRun=0;lastPoll=$null;lastFailure=$null;phase='idle';reason='';published=$published;report=@{error=$null}}
    $request=@{schema=1;action=$Action;hostId='primary';approvalRun='200'}
    if($Action -in @('publish','prepare')){
        $request+=@{commit=('a'*40);version='0.4.2';verificationRun='100';releaseId='30';manifestSha256=('b'*64);candidateSha256=('c'*64);timing='now';notBefore='';windowStart='02:00';windowEnd='03:00';timeZone='Eastern Standard Time';days=@('Sunday')}
    }
    if($Mode -eq 'future'){$request.timing='at';$request.notBefore=[DateTimeOffset]::UtcNow.AddDays(1).ToString('yyyy-MM-ddTHH:mm:ssZ')}
    if($Mode -eq 'missed'){$request.timing='at';$request.notBefore=[DateTimeOffset]::UtcNow.AddHours(-2).ToString('yyyy-MM-ddTHH:mm:ssZ')}
    if($Mode -eq 'other-host'){$request.hostId='standby'}
    $run=@{id=200;head_sha=('a'*40);path='.github/workflows/desktop-releases.yml';event='workflow_dispatch';head_branch='main';head_repository=@{full_name='owner/repo'};actor=@{login='owner'};triggering_actor=@{login='owner'};status='completed';conclusion='success'}
    if($Mode -eq 'untrusted'){$run.triggering_actor.login='other'}
    if($Mode -eq 'legacy'){$run.path='.github/workflows/backend-deployment.yml'}
    $verification=@{id=100;run_attempt=2;head_sha=('a'*40);path='.github/workflows/verify.yml';event='push';head_branch='main';head_repository=@{full_name='owner/repo'};status='completed';conclusion='success'}
    $jobs=@('Windows desktop and Python','Backend and PostgreSQL migrations','Desktop and backend compatibility','Release gate') | ForEach-Object {@{name=$_;conclusion='success'}}
    Write-DeploymentJson (Join-Path $fixture 'scenario.json') @{mode=$Mode;runs=@($run);verification=$verification;jobs=@($jobs)}
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zipPath=Join-Path $fixture 'request.zip';if(Test-Path $zipPath){[IO.File]::Delete($zipPath)}
    $zip=[IO.Compression.ZipFile]::Open($zipPath,[IO.Compression.ZipArchiveMode]::Create)
    try{$entry=$zip.CreateEntry('request.json');$writer=[IO.StreamWriter]::new($entry.Open());try{$writer.Write(($request|ConvertTo-Json -Depth 10))}finally{$writer.Dispose()}}finally{$zip.Dispose()}
    Add-Type -AssemblyName System.Security
    [IO.File]::WriteAllBytes($tokenFile,[Security.Cryptography.ProtectedData]::Protect([Text.Encoding]::UTF8.GetBytes('inert-test'),$null,[Security.Cryptography.DataProtectionScope]::LocalMachine))
    if($Mode -eq 'recovery'){
        Write-DeploymentJson (Join-Path $homePath 'desktop-transaction.json') @{previousPublished=$published}
        [IO.File]::Delete($tokenFile)
    }
    $priorError=$ErrorActionPreference
    try{
        $ErrorActionPreference='Continue'
        & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $fixture 'Invoke-DesktopAgent.ps1') -AgentHome $homePath *> (Join-Path $homePath 'output.log')
        $code=$LASTEXITCODE
    }finally{$ErrorActionPreference=$priorError}
    return @{exit=$code;home=$homePath;state=(Get-Content (Join-Path $homePath 'state.json') -Raw | ConvertFrom-Json);called=(Test-Path (Join-Path $homePath 'published-called'))}
}
$script:passed=0
function Require([bool]$Value){if(!$Value){throw "Agent assertion failed. Evidence: $fixture"}}
function Check([string]$Name,[scriptblock]$Body){& $Body;$script:passed++;Write-Output "PASS: $Name"}
Check 'Approved publication updates separate host state' {$r=RunFixture 'normal';Require ($r.exit -eq 0 -and $r.called -and $r.state.phase -eq 'published')}
Check 'Paused agent retains the approved queue without publishing' {$r=RunFixture 'normal' 'publish' $true;Require ($r.exit -eq 0 -and !$r.called -and $r.state.paused -and $null -ne $r.state.pending)}
Check 'Future schedule queues and missed window pauses' {
    $r=RunFixture 'future';Require ($r.exit -eq 0 -and !$r.called -and $r.state.phase -eq 'queued')
    $r=RunFixture 'missed';Require (!$r.called -and $r.state.paused -and $r.state.reason -eq 'window_missed')
}
Check 'Tampered publication and legacy approvals cannot publish' {
    foreach($mode in @('tampered','legacy','failure')){$r=RunFixture $mode;Require ($r.exit -ne 0 -and $r.state.paused -and $r.state.phase -eq 'failed')}
}
Check 'Other host and untrusted initiator never reach publication' {
    foreach($mode in @('other-host','untrusted')){$r=RunFixture $mode;Require ($r.exit -eq 0 -and !$r.called)}
}
Check 'Initial prepare is never consumed as a publication' {$r=RunFixture 'normal' 'prepare';Require ($r.exit -eq 0 -and !$r.called -and $null -eq $r.state.pending)}
Check 'Pause, resume, cancel and status do not publish anything' {
    foreach($action in @('pause','resume','cancel','status')){$r=RunFixture 'normal' $action;Require ($r.exit -eq 0 -and !$r.called)}
}
Check 'Network outage preserves pause choice and reports offline' {$r=RunFixture 'network';Require ($r.exit -ne 0 -and !$r.called -and !$r.state.paused -and $r.state.phase -eq 'offline')}
Check 'Recovery precedes even missing token access' {$r=RunFixture 'recovery';Require (!$r.called -and (Test-Path (Join-Path $r.home 'recovered')) -and $r.state.paused)}
Write-Output "$script:passed desktop agent checks passed; inert adapters only, no host/service/network access."
$global:LASTEXITCODE=0
