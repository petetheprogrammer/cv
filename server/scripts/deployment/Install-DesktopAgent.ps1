#Requires -RunAsAdministrator
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$BackendAgentHome,[Parameter(Mandatory=$true)][string]$AgentHome,
      [Parameter(Mandatory=$true)][ValidatePattern('^[1-9][0-9]{0,19}$')][string]$ApprovalRun,
      [ValidateRange(1024,65535)][int]$Port=5090)
. "$PSScriptRoot/Desktop.Common.ps1"
$BackendAgentHome=Assert-LocalDeploymentPath $BackendAgentHome
$AgentHome=Assert-LocalDeploymentPath $AgentHome
if((Test-Path -LiteralPath $AgentHome) -or (Get-ScheduledTask -TaskName ApolloDesktopPublication -ErrorAction SilentlyContinue) -or
   (Get-Service SleetVisionUpdateBeta -ErrorAction SilentlyContinue)){throw 'An existing desktop installation must be preserved; do not rerun setup.'}
if(Get-NetTCPConnection -State Listen -LocalPort $Port -ErrorAction SilentlyContinue){throw 'Select an unused loopback port.'}
$backendSettings=Get-Content -LiteralPath (Join-Path $BackendAgentHome 'settings.json') -Raw | ConvertFrom-Json
if($backendSettings.schema -ne 2 -or $backendSettings.repository -cne 'petetheprogrammer/cv'){throw 'Expected the existing configured v2 host agent.'}
$tokenFile=Assert-LocalDeploymentPath (Join-Path $BackendAgentHome 'github-token.dpapi') $BackendAgentHome
Add-Type -AssemblyName System.Security
$plain=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($tokenFile),$null,[Security.Cryptography.DataProtectionScope]::LocalMachine)
try{$token=[Text.Encoding]::UTF8.GetString($plain)}finally{[Array]::Clear($plain,0,$plain.Length)}
try{
    $run=Invoke-DeploymentApi $backendSettings.repository "actions/runs/$ApprovalRun" $token
    Assert-DesktopApproval $run $backendSettings
    $commit=$run.head_sha
    $main=Invoke-DeploymentApi $backendSettings.repository 'branches/main' $token
    if($main.commit.sha -cne $commit){throw 'Initial setup must use the currently approved main.'}
    # Before local writes, verify this installer and every operation dependency against reviewed source.
    $sources=@{}
    foreach($name in @('Desktop.Common.ps1','Deployment.Common.ps1','HostOperations.Common.ps1','Invoke-DesktopAgent.ps1','Install-DesktopAgent.ps1','../Install-UpdateHost.ps1')){
        $relative=if($name.StartsWith('../')){'server/scripts/'+$name.Substring(3)}else{'server/scripts/deployment/'+$name}
        $source=Invoke-DeploymentApi $backendSettings.repository "contents/$($relative)?ref=$commit" $token
        $bytes=[Convert]::FromBase64String($source.content)
        if($source.encoding -cne 'base64' -or $source.type -cne 'file' -or
           [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $PSScriptRoot $name))) -cne [Convert]::ToBase64String($bytes)){throw 'Setup scripts differ from reviewed main.'}
        $sources[$name]=$bytes
    }
    $configSource=Invoke-DeploymentApi $backendSettings.repository "contents/distribution/beta-release.json?ref=$commit" $token
    $trust=[Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($configSource.content)) | ConvertFrom-Json
    $null=New-Item -ItemType Directory -Path $AgentHome
    Protect-DeploymentDirectory $AgentHome
    $scripts=Join-Path $AgentHome 'scripts/deployment';$null=New-Item -ItemType Directory -Path $scripts
    foreach($name in $sources.Keys){[IO.File]::WriteAllBytes((Join-Path $scripts $name),$sources[$name])}
    $artifacts=Invoke-DeploymentApi $backendSettings.repository "actions/runs/$ApprovalRun/artifacts?per_page=100" $token
    foreach($kind in @('request','origin')){
        $artifact=@($artifacts.artifacts | Where-Object name -CEQ "desktop-$kind-$ApprovalRun")
        if($artifact.Count -ne 1){throw 'Initial setup artifacts are missing or ambiguous.'}
        Save-DeploymentArtifact $backendSettings.repository $artifact[0] $token (Join-Path $AgentHome "$kind.zip") -MaxBytes 5368709120
        Expand-DeploymentArchive (Join-Path $AgentHome "$kind.zip") (Join-Path $AgentHome $kind) -MaxBytes 5368709120
    }
    $request=Get-Content -LiteralPath (Join-Path $AgentHome 'request/request.json') -Raw | ConvertFrom-Json
    Assert-DesktopRequest $request
    if($request.action -cne 'prepare' -or $request.commit -cne $commit -or [string]$request.approvalRun -cne $ApprovalRun){throw 'Use the explicitly approved first-host setup artifact.'}
    $verification=Invoke-DeploymentApi $backendSettings.repository "actions/runs/$($request.verificationRun)" $token
    $jobs=Invoke-DeploymentApi $backendSettings.repository "actions/runs/$($request.verificationRun)/attempts/$($verification.run_attempt)/jobs?per_page=100" $token
    Assert-HostVerification $verification $jobs.jobs $backendSettings $commit
    $value=Assert-DesktopPublication (Join-Path $AgentHome 'request') $trust $request
    $settings=[pscustomobject]@{schema=1;repository=$backendSettings.repository;owner=$backendSettings.owner;hostId=$request.hostId;
        initialCommit=$commit;tokenFile=$tokenFile;publicSpki=$trust.publicSpki;manifestUrl=$trust.manifestUrl;port=$Port;
        originExe=(Join-Path $AgentHome 'hosting/app/Apollo.UpdateHost.exe');originFiles=$null;originConfig=(Join-Path $AgentHome 'hosting/update-host.json');
        publications=(Join-Path $AgentHome 'hosting/releases');acceptAfter=[DateTimeOffset]::UtcNow.ToString('o')}
    # The official installer creates only the separate Beta service. No DNS/tunnel/backend changes.
    & (Join-Path $scripts '../Install-UpdateHost.ps1') -UnsignedBeta -PublishedApplication (Join-Path $AgentHome 'origin') `
        -PublicationDirectory (Join-Path $AgentHome 'request') -Root (Join-Path $AgentHome 'hosting') -Port $Port
    $appRoot=Split-Path -Parent $settings.originExe
    $inventory=@{}
    foreach($file in Get-ChildItem -LiteralPath $appRoot -File -Recurse){$inventory[$file.FullName.Substring($appRoot.Length+1)]=(Get-FileHash -LiteralPath $file.FullName).Hash}
    $settings.originFiles=[pscustomobject]$inventory
    $null=New-Item -ItemType Directory -Path $settings.publications
    $state=[pscustomobject]@{schema=1;paused=$true;pending=$null;lastRun=[long]$ApprovalRun;lastPoll=$null;lastFailure=$null;phase='paused';reason='';
        published=[pscustomobject]@{commit=$commit;version=$value.version;sequence=$value.sequence;manifestSha256=$request.manifestSha256;approvalRun=$ApprovalRun};
        report=[pscustomobject]@{id=$null;commit=$null;at=$null;description=$null;error=$null}}
    Wait-DesktopOrigin $settings $request.manifestSha256
    Publish-DesktopReport $settings $state $token
    Write-DeploymentJson (Join-Path $AgentHome 'settings.json') $settings
    Write-DeploymentJson (Join-Path $AgentHome 'state.json') $state
    $arguments='-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "'+(Join-Path $scripts 'Invoke-DesktopAgent.ps1')+'" -AgentHome "'+$AgentHome+'"'
    $action=New-ScheduledTaskAction -Execute "$env:SystemRoot/System32/WindowsPowerShell/v1.0/powershell.exe" -Argument $arguments
    $trigger=New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes(1) -RepetitionInterval (New-TimeSpan -Minutes 1)
    $principal=New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
    $options=New-ScheduledTaskSettingsSet -MultipleInstances IgnoreNew -ExecutionTimeLimit (New-TimeSpan -Minutes 30) -StartWhenAvailable
    Register-ScheduledTask -TaskName ApolloDesktopPublication -Action $action -Trigger $trigger -Principal $principal -Settings $options | Out-Null
    Write-Output 'Desktop host installed and paused. Existing backend agent/token/services were preserved. Configure the reviewed HTTPS route, then verify the public feed and first client installation.'
}finally{$token=$null}
