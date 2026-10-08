[CmdletBinding()]
param([string]$Results='artifacts/verification/backend-deployment')
. "$PSScriptRoot/Deployment.Common.ps1"
$resultsRoot = [IO.Path]::GetFullPath($Results)
$null = New-Item -ItemType Directory -Path $resultsRoot -Force
$fixture = Join-Path $resultsRoot ([guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $fixture
$script:passed = 0
function Check([string]$Name, [scriptblock]$Test) {
    & $Test
    $script:passed++
    Write-Output "PASS: $Name"
}
function Require([bool]$Value) { if (!$Value) { throw 'Assertion failed.' } }
function Reject([scriptblock]$Test) {
    $rejected=$false
    try { & $Test } catch { $rejected=$true }
    if (!$rejected) { throw 'Expected rejection.' }
}
function Request {
    return [pscustomobject]@{schema=1;action='deploy';approvalRun='200';commit=('a'*40);verificationRun='100';timing='window';notBefore='';windowStart='02:00';windowEnd='03:00';timeZone='Eastern Standard Time';days=@('Sunday','Monday','Tuesday','Wednesday','Thursday','Friday','Saturday')}
}
function Clone($Object) { return ($Object | ConvertTo-Json -Depth 16 | ConvertFrom-Json) }
function ZipFixture([string]$Name, [hashtable]$Entries) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $path = Join-Path $fixture ($Name+'.zip')
    $zip=[IO.Compression.ZipFile]::Open($path, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($key in $Entries.Keys) {
            $entry=$zip.CreateEntry($key)
            $writer=[IO.StreamWriter]::new($entry.Open())
            try {$writer.Write($Entries[$key])} finally {$writer.Dispose()}
        }
    } finally {$zip.Dispose()}
    return $path
}
Check 'Summer window uses Eastern daylight time' {
    $r=Request
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-09T05:59:00Z')))
    Require (Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-09T06:00:00Z'))
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-09T07:00:00Z')))
}
Check 'Winter window follows standard time' {
    $r=Request
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2026-12-09T06:00:00Z')))
    Require (Test-DeploymentDue $r $false ([DateTimeOffset]'2026-12-09T07:00:00Z'))
}
Check 'Spring skipped hour waits for the next daily window' {
    $r=Request
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2027-03-14T07:00:00Z')))
    Require (Test-DeploymentDue $r $false ([DateTimeOffset]'2027-03-15T06:00:00Z'))
}
Check 'Fall repeated hour still obeys wall time and pause' {
    $r=Request; $r.windowStart='01:00';$r.windowEnd='02:00'
    Require (Test-DeploymentDue $r $false ([DateTimeOffset]'2026-11-01T05:30:00Z'))
    Require (Test-DeploymentDue $r $false ([DateTimeOffset]'2026-11-01T06:30:00Z'))
    Require (!(Test-DeploymentDue $r $true ([DateTimeOffset]'2026-11-01T06:30:00Z')))
}
Check 'Weekdays and overnight windows use the opening day' {
    $r=Request;$r.days=@('Friday');$r.windowStart='23:00';$r.windowEnd='02:00'
    Require (Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-10T05:00:00Z'))
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-09T05:00:00Z')))
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-10T06:00:00Z')))
}
Check 'Exact date honors explicit offset and expires after an hour' {
    $r=Request;$r.timing='at';$r.notBefore='2026-10-09T02:00:00-04:00'
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-09T05:59:59Z')))
    Require (Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-09T06:00:00Z'))
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-09T07:00:00Z')))
    Require (!(Test-DeploymentDue $r $false ([DateTimeOffset]'2026-10-10T06:00:00Z')))
}
Check 'Immediate deployment cannot bypass pause' {
    $r=Request;$r.timing='now'
    Require (Test-DeploymentDue $r $false)
    Require (!(Test-DeploymentDue $r $true))
}
Check 'Ambiguous date, invalid zone, invalid days and empty window fail closed' {
    $r=Request;$r.timing='at';$r.notBefore='2026-10-09T02:00:00';Reject {Assert-DeploymentRequest $r}
    $r=Request;$r.timeZone='not-a-time-zone';Reject {Assert-DeploymentRequest $r}
    $r=Request;$r.days=@('Fri');Reject {Assert-DeploymentRequest $r}
    $r=Request;$r.windowEnd=$r.windowStart;Reject {Assert-DeploymentRequest $r}
    $r=Request;$r.windowStart='25:00';Reject {Assert-DeploymentRequest $r}
}
Check 'Pause and resume preserve the queued version and its schedule' {
    $state=[pscustomobject]@{paused=$false;pending=$null;lastRun=0;lastStatus=''}
    Update-DeploymentState $state (Request) 'fixture'
    Update-DeploymentState $state ([pscustomobject]@{schema=1;action='pause';approvalRun='201'}) ''
    Require ($state.paused -and $state.pending.request.approvalRun -eq '200')
    Update-DeploymentState $state ([pscustomobject]@{schema=1;action='resume';approvalRun='202'}) ''
    Require (!$state.paused -and $state.pending.request.timing -eq 'window')
}
Check 'New approval replaces pending version but does not clear pause' {
    $state=[pscustomobject]@{paused=$true;pending=$null;lastRun=0;lastStatus=''}
    Update-DeploymentState $state (Request) 'fixture'
    $r=Request;$r.commit='b'*40;$r.approvalRun='203'
    Update-DeploymentState $state $r 'fixture2'
    Require ($state.paused -and $state.pending.request.commit -ceq ('b'*40))
    Update-DeploymentState $state ([pscustomobject]@{schema=1;action='cancel';approvalRun='204'}) ''
    Require ($state.paused -and $null -eq $state.pending)
}
$validRun=[pscustomobject]@{head_sha=('a'*40);head_branch='main';head_repository=@{full_name='owner/repo'};path='.github/workflows/verify.yml';event='push';status='completed';conclusion='success'}
$jobs=@('Windows desktop and Python','Backend and PostgreSQL migrations','Release gate') | ForEach-Object {[pscustomobject]@{name=$_;conclusion='success'}}
Check 'Only the exact successful main push and all required jobs qualify' {
    Assert-VerificationRun $validRun $jobs 'owner/repo' ('a'*40)
    Reject {Assert-VerificationRun $validRun $jobs 'owner/repo' ('b'*40)}
    $r=Clone $validRun;$r.event='pull_request';Reject {Assert-VerificationRun $r $jobs 'owner/repo' ('a'*40)}
    $r=Clone $validRun;$r.head_repository.full_name='fork/repo';Reject {Assert-VerificationRun $r $jobs 'owner/repo' ('a'*40)}
    Reject {Assert-VerificationRun $validRun @($jobs[0],$jobs[1]) 'owner/repo' ('a'*40)}
    $j=Clone $jobs;$j[0].conclusion='skipped';Reject {Assert-VerificationRun $validRun $j 'owner/repo' ('a'*40)}
}
Check 'Approval rejects another actor, rerunner, branch and workflow' {
    $r=[pscustomobject]@{path='.github/workflows/backend-deployment.yml';event='workflow_dispatch';head_branch='main';head_repository=@{full_name='owner/repo'};actor=@{login='owner'};triggering_actor=@{login='owner'};status='completed';conclusion='success'}
    Assert-ApprovalRun $r 'owner/repo' 'owner'
    foreach ($property in @('actor','triggering_actor')) {
        $bad=Clone $r;$bad.$property.login='someone';Reject {Assert-ApprovalRun $bad 'owner/repo' 'owner'}
    }
    $bad=Clone $r;$bad.head_branch='feature';Reject {Assert-ApprovalRun $bad 'owner/repo' 'owner'}
    $bad=Clone $r;$bad.path='.github/workflows/other.yml';Reject {Assert-ApprovalRun $bad 'owner/repo' 'owner'}
}
Check 'Safe zip extracts while traversal never writes outside its target' {
    $zip=ZipFixture safe @{'runtime/file.txt'='valid'}
    Expand-DeploymentArchive $zip (Join-Path $fixture 'safe')
    Require ([IO.File]::ReadAllText((Join-Path $fixture 'safe/runtime/file.txt')) -ceq 'valid')
    $zip=ZipFixture traversal @{'../escaped.txt'='bad'}
    Reject {Expand-DeploymentArchive $zip (Join-Path $fixture 'traversal')}
    Require (!(Test-Path -LiteralPath (Join-Path $fixture 'escaped.txt')))
}
Check 'Windows paths, alternate streams, devices and case duplicates are rejected' {
    $i=0
    foreach ($name in @('C:/bad.txt','/root.txt','folder\bad.txt','file.txt:stream','NUL.txt','folder/CON','file.','dir/../bad')) {
        $i++;$zip=ZipFixture "unsafe$i" @{$name='bad'}
        Reject {Expand-DeploymentArchive $zip (Join-Path $fixture "unsafe$i")}
    }
    $zip=ZipFixture duplicate @{'one.txt'='x'}
    $archive=[IO.Compression.ZipFile]::Open($zip,[IO.Compression.ZipArchiveMode]::Update)
    try {$null=$archive.CreateEntry('ONE.txt')} finally {$archive.Dispose()}
    Reject {Expand-DeploymentArchive $zip (Join-Path $fixture 'duplicate')}
}
Check 'Mixed-separator extraction roots preserve containment' {
    $zip=ZipFixture mixed @{'runtime/file.txt'='valid'}
    # Match the Actions workflow's "$PWD/unpacked" destination on Windows.
    $mixed="$fixture/mixed"
    Expand-DeploymentArchive $zip $mixed
    Require ([IO.File]::ReadAllText((Join-Path $mixed 'runtime/file.txt')) -ceq 'valid')
    $normalized=Assert-LocalDeploymentPath (Join-Path $mixed 'runtime/file.txt') "$mixed/./"
    Require ($normalized -ceq [IO.Path]::GetFullPath((Join-Path $mixed 'runtime/file.txt')))
    Reject {Assert-LocalDeploymentPath "$mixed/../escaped.txt" $mixed}
    Reject {Assert-LocalDeploymentPath "$fixture/mixed-sibling/file.txt" $mixed}
    Reject {Assert-LocalDeploymentPath $mixed $mixed}
}
Check 'Archive symlinks are rejected before extraction' {
    $zip=ZipFixture symlink @{'link'='target'}
    $archive=[IO.Compression.ZipFile]::Open($zip,[IO.Compression.ZipArchiveMode]::Update)
    try {$archive.Entries[0].ExternalAttributes=(0xA1FF -shl 16)} finally {$archive.Dispose()}
    Reject {Expand-DeploymentArchive $zip (Join-Path $fixture 'symlink')}
}
Check 'Package hashes reject changed or added executable content' {
    $root=Join-Path $fixture 'payload';$null=New-Item -ItemType Directory -Path (Join-Path $root 'wwwroot') -Force
    $files=@('Apollo.Server.exe','Apollo.Server.dll','Apollo.Server.runtimeconfig.json','coreclr.dll','appsettings.json','wwwroot/site.css')
    foreach ($name in $files) {[IO.File]::WriteAllText((Join-Path $root $name),'inert fixture, not executable')}
    $inventory=@($files | ForEach-Object {@{path=$_;sha256=(Get-FileHash -LiteralPath (Join-Path $root $_)).Hash.ToLowerInvariant()}})
    $manifest=[pscustomobject]@{schema=1;commit=('a'*40);runtime='win-x64';selfContained=$true;migrations=@('fixture');files=$inventory}
    Assert-BackendPackage $root $manifest ('a'*40)
    [IO.File]::WriteAllText((Join-Path $root 'extra.dll'),'unexpected')
    Reject {Assert-BackendPackage $root $manifest ('a'*40)}
    [IO.File]::Delete((Join-Path $root 'extra.dll'))
    [IO.File]::WriteAllText((Join-Path $root 'Apollo.Server.dll'),'tampered')
    Reject {Assert-BackendPackage $root $manifest ('a'*40)}
}
Check 'State replacement is atomic and preserves full values' {
    $file=Join-Path $fixture 'state.json'
    Write-DeploymentJson $file @{paused=$true;value='first'}
    Write-DeploymentJson $file @{paused=$false;value='second'}
    $state=Get-Content -Raw -LiteralPath $file | ConvertFrom-Json
    Require (!$state.paused -and $state.value -ceq 'second')
}
Check 'Successful switch journals before mutation and finishes after health' {
    $events=[Collections.Generic.List[string]]::new()
    Invoke-DeploymentSwitch {$events.Add('journal')} {$events.Add('switch')} {$events.Add('healthy')} {$events.Add('rollback')} {$events.Add('finish')}
    Require (($events -join ',') -ceq 'journal,switch,healthy,finish')
}
Check 'Failed health rolls back and remains a failed deployment' {
    $events=[Collections.Generic.List[string]]::new()
    Reject {Invoke-DeploymentSwitch {$events.Add('journal')} {$events.Add('switch')} {throw 'unhealthy'} {$events.Add('rollback')} {$events.Add('finish')}}
    Require (($events -join ',') -ceq 'journal,switch,rollback')
}
Check 'Failed journal never touches the service' {
    $events=[Collections.Generic.List[string]]::new()
    Reject {Invoke-DeploymentSwitch {throw 'disk full'} {$events.Add('switch')} {} {$events.Add('rollback')} {}}
    Require ($events.Count -eq 0)
}
Check 'Failed switch attempts rollback and failed rollback remains visible' {
    $events=[Collections.Generic.List[string]]::new()
    Reject {Invoke-DeploymentSwitch {} {throw 'switch failed'} {} {$events.Add('rollback');throw 'recovery failed'} {}}
    Require (($events -join ',') -ceq 'rollback')
}
Check 'Local path guard rejects drive-relative and UNC destinations' {
    Reject {Assert-LocalDeploymentPath 'C:relative'}
    Reject {Assert-LocalDeploymentPath '\root-relative'}
    Reject {Assert-LocalDeploymentPath '\\server\share\file'}
    Reject {Assert-LocalDeploymentPath (Join-Path $fixture '../escape') $fixture}
}
Check 'Run pagination preserves commands older than the first hundred' {
    function Invoke-DeploymentApi($Repository,$Resource,$Token) {
        if ($Resource.EndsWith('page=1')) { $ids=300..201 } else { $ids=200..195 }
        return @{workflow_runs=@($ids | ForEach-Object {@{id=$_;created_at='2026-10-08T12:00:00Z'}})}
    }
    $runs=@(Get-NewBackendRuns ([pscustomobject]@{repository='owner/repo';acceptAfter='2026-10-01T00:00:00Z'}) 197 'inert')
    Require ($runs.Count -eq 103 -and @($runs | Where-Object id -eq 198).Count -eq 1)
}
# Run the real poller in subprocesses with a local fake transport/install adapter.
# The copied poller is byte-identical; no production implementation is imported.
$agentFixture=Join-Path $fixture 'agent';$null=New-Item -ItemType Directory -Path $agentFixture
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Invoke-BackendAgent.ps1') -Destination $agentFixture
$fakeHost=@'
. '__COMMON__'
$scenario=Get-Content -Raw -LiteralPath "$PSScriptRoot/scenario.json" | ConvertFrom-Json
function Get-NewBackendRuns($Settings,$LastRun,$Token) {
    if ($scenario.mode -eq 'network-failure') { throw [Net.WebException]::new('fixture offline') }
    return @($scenario.runs | Where-Object {[long]$_.id -gt $LastRun})
}
function Invoke-DeploymentApi($Repository,$Resource,$Token) {
    if ($Resource -match '^actions/runs/([0-9]+)/artifacts') {return @{artifacts=@(@{name="backend-request-$($Matches[1])"})}}
    if ($Resource -match '^actions/runs/100/jobs') {return @{jobs=$scenario.jobs}}
    if ($Resource -eq 'actions/runs/100') {return $scenario.verification}
    $run=@($scenario.runs | Where-Object {$Resource -eq "actions/runs/$($_.id)"})
    if ($run.Count -eq 1) {return $run[0]}
    throw 'Fixture refused unexpected API access.'
}
function Save-DeploymentArtifact($Repository,$Artifact,$Token,$Destination) {Copy-Item -LiteralPath "$PSScriptRoot/request.zip" -Destination $Destination}
function Invoke-PublicBackendInstall($Settings,$Request,$RequestDirectory,$AgentHome,$StillApproved) {
    [IO.File]::WriteAllText((Join-Path $AgentHome 'install-called'),$Request.commit)
    if ($scenario.mode -eq 'install-failure') {throw 'AUTO_FIXTURE_FAILED'}
    return @{status='deployed';commit=$Request.commit;approvalRun=$Request.approvalRun}
}
function Restore-BackendTransaction($Settings,$JournalPath) {
    [IO.File]::WriteAllText((Join-Path (Split-Path $JournalPath -Parent) 'recovered'),'true')
    [IO.File]::Delete($JournalPath)
}
'@
[IO.File]::WriteAllText((Join-Path $agentFixture 'Host.Common.ps1'),$fakeHost.Replace('__COMMON__',(Join-Path $PSScriptRoot 'Deployment.Common.ps1').Replace("'","''")))
function RunAgentFixture([string]$Mode, $Request, [bool]$Paused=$false) {
    $fixtureHome=Join-Path $agentFixture ([guid]::NewGuid().ToString('N'))
    $null=New-Item -ItemType Directory -Path (Join-Path $fixtureHome 'inbox') -Force
    Write-DeploymentJson (Join-Path $fixtureHome 'settings.json') @{repository='owner/repo';owner='owner';acceptAfter='2026-10-01T00:00:00Z'}
    Write-DeploymentJson (Join-Path $fixtureHome 'state.json') @{schema=1;paused=$Paused;lastRun=0;pending=$null;installed=$null;lastPoll=$null;lastFailure=$null;lastStatus='fixture'}
    $run=@{id=200;head_sha=('a'*40);path='.github/workflows/backend-deployment.yml';event='workflow_dispatch';head_branch='main';head_repository=@{full_name='owner/repo'};actor=@{login='owner'};triggering_actor=@{login='owner'};status='completed';conclusion='success';created_at='2026-10-08T12:00:00Z'}
    Write-DeploymentJson (Join-Path $agentFixture 'scenario.json') @{mode=$Mode;runs=@($run);jobs=$jobs;verification=$validRun}
    $zip=ZipFixture ([guid]::NewGuid().ToString('N')) @{'request.json'=($Request|ConvertTo-Json -Depth 16)}
    Copy-Item -LiteralPath $zip -Destination (Join-Path $agentFixture 'request.zip') -Force
    Add-Type -AssemblyName System.Security
    $bytes=[Text.Encoding]::UTF8.GetBytes('inert-test-value-not-a-credential')
    [IO.File]::WriteAllBytes((Join-Path $fixtureHome 'github-token.dpapi'),[Security.Cryptography.ProtectedData]::Protect($bytes,$null,[Security.Cryptography.DataProtectionScope]::LocalMachine))
    if ($Mode -eq 'recovery') {
        [IO.File]::WriteAllText((Join-Path $fixtureHome 'transaction.json'),'{}')
        [IO.File]::Delete((Join-Path $fixtureHome 'github-token.dpapi'))
    }
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $agentFixture 'Invoke-BackendAgent.ps1') -AgentHome $fixtureHome *> (Join-Path $fixtureHome 'output.log')
    return @{exit=$LASTEXITCODE;home=$fixtureHome;state=(Get-Content -Raw -LiteralPath (Join-Path $fixtureHome 'state.json')|ConvertFrom-Json)}
}
Check 'Real agent queues a future window without calling the installer' {
    $r=Request;$r.timing='at';$r.notBefore=[DateTimeOffset]::UtcNow.AddDays(1).ToString('yyyy-MM-ddTHH:mm:ssZ')
    $observed=RunAgentFixture 'success' $r
    Require ($observed.exit -eq 0 -and $null -ne $observed.state.pending -and !(Test-Path -LiteralPath (Join-Path $observed.home 'install-called')))
}
Check 'Real agent respects pause even for an immediate approval' {
    $r=Request;$r.timing='now'
    $observed=RunAgentFixture 'success' $r $true
    Require ($observed.exit -eq 0 -and $observed.state.paused -and !(Test-Path -LiteralPath (Join-Path $observed.home 'install-called')))
}
Check 'Real agent records successful installation and clears pending state' {
    $r=Request;$r.timing='now'
    $observed=RunAgentFixture 'success' $r
    Require ($observed.exit -eq 0 -and $null -eq $observed.state.pending -and $observed.state.installed.commit -ceq ('a'*40))
}
Check 'Real agent pauses a failed install and never records success' {
    $r=Request;$r.timing='now'
    $observed=RunAgentFixture 'install-failure' $r
    Require ($observed.exit -eq 1 -and $observed.state.paused -and $null -eq $observed.state.installed -and $observed.state.lastStatus.Contains('AUTO_FIXTURE_FAILED'))
}
Check 'Real agent retries a network outage without changing pause preference' {
    $observed=RunAgentFixture 'network-failure' (Request)
    Require ($observed.exit -eq 1 -and !$observed.state.paused -and $observed.state.lastStatus.Contains('retry'))
}
Check 'Real agent prioritizes interrupted recovery without a GitHub credential' {
    $observed=RunAgentFixture 'recovery' (Request)
    Require ($observed.exit -eq 1 -and $observed.state.paused -and (Test-Path -LiteralPath (Join-Path $observed.home 'recovered')) -and $null -eq $observed.state.installed)
}
Write-DeploymentJson (Join-Path $resultsRoot 'summary.json') @{passed=$script:passed;fixtures=$fixture;productionContacted=$false}
Write-Output "$script:passed passed; no production services, database or credentials were used."
$global:LASTEXITCODE=0
