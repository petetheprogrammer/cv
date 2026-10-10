[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$AgentHome,
    [Parameter(Mandatory=$true)][string]$Commit,
    [Parameter(Mandatory=$true)][string]$VerificationRun,
    [Parameter(Mandatory=$true)][string]$PublisherSpki,
    [Parameter(Mandatory=$true)][guid]$AuditOwnerId,
    [ValidatePattern('^[a-z][a-z0-9-]{0,31}$')][string]$HostId='primary'
)
. "$PSScriptRoot/Host.Common.ps1"
. "$PSScriptRoot/HostOperations.Common.ps1"
$principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run this one-time agent upgrade in administrator PowerShell.' }
$AgentHome=Assert-LocalDeploymentPath $AgentHome
if ($Commit -cnotmatch '^[a-f0-9]{40}$' -or $VerificationRun -cnotmatch '^[1-9][0-9]{0,19}$' -or $AuditOwnerId -eq [guid]::Empty) { throw 'Invalid setup identity.' }
$pin=[Convert]::FromBase64String($PublisherSpki)
if ($pin.Length -ne 91) { throw 'Use the P-256 package publisher PUBLIC SPKI, not the lease authority or a private key.' }
$settingsPath=Join-Path $AgentHome 'settings.json'; $statePath=Join-Path $AgentHome 'state.json'
$oldSettings=Get-Content -LiteralPath $settingsPath -Raw | ConvertFrom-Json
$oldState=Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
if ($oldSettings.schema -ne 1 -or $oldState.schema -ne 1 -or $null -ne $oldState.pending) { throw 'Upgrade requires a version-1 agent with no queued operation.' }
foreach ($name in @('transaction.json','maintenance.json')) { if (Test-Path -LiteralPath (Join-Path $AgentHome $name)) { throw 'Recover the existing operation before upgrading the agent.' } }
$context=Get-BackendHostContext $oldSettings
if (!(Test-BackendHealth $context.root)) { throw 'Backend must be healthy before agent setup.' }
$runningDirectory=Split-Path $context.previous -Parent
if ((Split-Path $runningDirectory -Leaf) -cnotmatch '^server-([a-f0-9]{40})$') { throw 'Running release identity is not recognizable.' }
$runningCommit=$Matches[1]
$lock=[IO.File]::Open((Join-Path $AgentHome 'agent.lock'),'OpenOrCreate','ReadWrite','None')
$task=Get-ScheduledTask -TaskName ApolloBackendDeployment
$enabled=$task.State -ne 'Disabled'
$changed=$false; $switched=$false; $token=$null; $plain=$null
try {
    # Re-read under the lock: a poll could have completed during initial health checks.
    $oldState=Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
    if ($oldState.schema -ne 1 -or $null -ne $oldState.pending -or
        (Test-Path -LiteralPath (Join-Path $AgentHome 'transaction.json'))) {throw 'Agent state changed; inspect before setup.'}
    $context=Get-BackendHostContext $oldSettings
    $runningDirectory=Split-Path $context.previous -Parent
    if ((Split-Path $runningDirectory -Leaf) -cnotmatch '^server-([a-f0-9]{40})$') {throw 'Running identity changed.'}
    $runningCommit=$Matches[1]
    Write-Output 'One-time setup: enter a repository-restricted token with Actions: read, Contents: read, Deployments: read/write. No source write or workflow-dispatch permission is needed.'
    $secure=Read-Host 'Host GitHub token' -AsSecureString
    $pointer=[Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure)
    try { $token=[Runtime.InteropServices.Marshal]::PtrToStringBSTR($pointer) } finally { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($pointer) }
    $main=Invoke-DeploymentApi $oldSettings.repository 'branches/main' $token
    if ($main.commit.sha -cne $Commit) { throw 'Setup must come from the current verified main.' }
    $run=Invoke-DeploymentApi $oldSettings.repository "actions/runs/$VerificationRun" $token
    $jobs=Invoke-DeploymentApi $oldSettings.repository "actions/runs/$VerificationRun/jobs?per_page=100" $token
    Assert-HostVerification $run $jobs.jobs $oldSettings $Commit
    $null=Invoke-DeploymentApi $oldSettings.repository 'actions/workflows/host-operations.yml' $token
    $version=Join-Path $AgentHome ('versions/'+$Commit+'-'+[guid]::NewGuid().ToString('N'))
    $null=New-Item -ItemType Directory -Path (Join-Path $version 'deployment')
    Protect-DeploymentDirectory $version
    # Match local operational scripts byte-for-byte to the exact verified source.
    $names=@('Deployment.Common.ps1','Host.Common.ps1','HostOperations.Common.ps1','Maintenance.Common.ps1','Invoke-HostAgent.ps1','Upgrade-HostAgent.ps1')
    foreach ($name in $names+@('../Test-PublicHostingPreflight.ps1','../PublicHostingTransition.Common.ps1')) {
        $relative=if ($name.StartsWith('../')) {'server/scripts/'+$name.Substring(3)} else {'server/scripts/deployment/'+$name}
        $source=Invoke-DeploymentApi $oldSettings.repository "contents/$($relative)?ref=$Commit" $token
        if ($source.encoding -cne 'base64' -or $source.type -cne 'file') { throw 'Setup source is unavailable.' }
        $bytes=[Convert]::FromBase64String($source.content)
        $local=[IO.File]::ReadAllBytes((Join-Path $PSScriptRoot $name))
        if ([Convert]::ToBase64String($bytes) -cne [Convert]::ToBase64String($local)) { throw 'Local setup differs from verified main.' }
        [IO.File]::WriteAllBytes((Join-Path $version "deployment/$name"),$bytes)
    }
    # Establish the initial running identity against its tested artifact, rather than
    # trusting a directory name or an old receipt.
    $runs=Invoke-DeploymentApi $oldSettings.repository "actions/workflows/verify.yml/runs?head_sha=$runningCommit&event=push&branch=main&per_page=30" $token
    $prior=@($runs.workflow_runs | Where-Object { $_.head_sha -ceq $runningCommit -and $_.conclusion -ceq 'success' } | Select-Object -First 1)
    if ($prior.Count -ne 1) { throw 'Running version has no available successful main verification.' }
    $priorRun=Invoke-DeploymentApi $oldSettings.repository "actions/runs/$($prior[0].id)" $token
    $priorJobs=Invoke-DeploymentApi $oldSettings.repository "actions/runs/$($prior[0].id)/jobs?per_page=100" $token
    Assert-HostVerification $priorRun $priorJobs.jobs $oldSettings $runningCommit
    $artifacts=Invoke-DeploymentApi $oldSettings.repository "actions/runs/$($prior[0].id)/artifacts?per_page=100" $token
    $artifact=@($artifacts.artifacts | Where-Object name -CEQ "backend-$runningCommit")
    if ($artifact.Count -ne 1) { throw 'Running artifact has expired; establish verified running identity before upgrade.' }
    Save-DeploymentArtifact $oldSettings.repository $artifact[0] $token (Join-Path $version 'baseline.zip')
    Expand-DeploymentArchive (Join-Path $version 'baseline.zip') (Join-Path $version 'baseline')
    $manifest=Get-Content -LiteralPath (Join-Path $version "baseline/server-$runningCommit.json") -Raw | ConvertFrom-Json
    Assert-BackendPackage $runningDirectory $manifest $runningCommit
    $backup=Join-Path $version 'previous-agent'
    $null=New-Item -ItemType Directory -Path $backup
    foreach ($name in @('settings.json','state.json','github-token.dpapi')) { Copy-Item -LiteralPath (Join-Path $AgentHome $name) -Destination $backup }
    Export-ScheduledTask -TaskName ApolloBackendDeployment | Set-Content -LiteralPath (Join-Path $backup 'task.xml') -Encoding Unicode
    $settings=$oldSettings | ConvertTo-Json -Depth 20 | ConvertFrom-Json
    foreach ($pair in @{
        schema=2;hostId=$HostId;publisherSpki=$PublisherSpki;auditOwnerId=$AuditOwnerId.ToString()
        initialCommit=$runningCommit;initialCandidate=$context.previous
        initialExeHash=(Get-FileHash -LiteralPath $context.previous).Hash
        initialDllHash=(Get-FileHash -LiteralPath (Join-Path $runningDirectory 'Apollo.Server.dll')).Hash
        acceptAfter=[DateTimeOffset]::UtcNow.ToString('o')
    }.GetEnumerator()) { $settings | Add-Member -MemberType NoteProperty -Name $pair.Key -Value $pair.Value -Force }
    $state=[pscustomobject]@{
        schema=2;paused=$true;lastRun=0;pending=$null;installed=$null;lastPoll=$null;lastFailure=$null
        lastStatus='Agent upgraded; paused pending a new approval.';phase='paused';reason=''
        report=[pscustomobject]@{id=$null;commit=$null;at=$null;description=$null;error=$null}
    }
    # Verify the limited write permission using an honest paused observation. No deploy.
    Publish-HostReport $settings $state $token -Force
    Disable-ScheduledTask -TaskName ApolloBackendDeployment | Out-Null
    $changed=$true
    Add-Type -AssemblyName System.Security
    $plain=[Text.Encoding]::UTF8.GetBytes($token)
    [IO.File]::WriteAllBytes((Join-Path $AgentHome 'github-token.dpapi'),[Security.Cryptography.ProtectedData]::Protect($plain,$null,[Security.Cryptography.DataProtectionScope]::LocalMachine))
    Write-DeploymentJson $settingsPath $settings
    Write-DeploymentJson $statePath $state
    $arguments='-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "'+(Join-Path $version 'deployment/Invoke-HostAgent.ps1')+'" -AgentHome "'+$AgentHome+'"'
    $action=New-ScheduledTaskAction -Execute "$env:SystemRoot/System32/WindowsPowerShell/v1.0/powershell.exe" -Argument $arguments
    Set-ScheduledTask -TaskName ApolloBackendDeployment -Action $action | Out-Null
    Enable-ScheduledTask -TaskName ApolloBackendDeployment | Out-Null
    $switched=$true
    Write-Output 'Host agent upgraded and paused. No backend restart, build, migration or license change occurred. Resume and approve routine operations from Control Room.'
} finally {
    if ($changed -and !$switched) {
        foreach ($name in @('settings.json','state.json','github-token.dpapi')) { Copy-Item -LiteralPath (Join-Path $backup $name) -Destination (Join-Path $AgentHome $name) -Force }
        Set-ScheduledTask -TaskName ApolloBackendDeployment -Action $task.Actions | Out-Null
        if ($enabled) { Enable-ScheduledTask -TaskName ApolloBackendDeployment | Out-Null }
    }
    if ($null -ne $plain) { [Array]::Clear($plain,0,$plain.Length) }
    $token=$null; $secure=$null; $lock.Dispose()
}
