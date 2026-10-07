[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [Parameter(Mandatory=$true)][string]$CandidateDirectory,
    [Parameter(Mandatory=$true)][string]$VerifiedBackup,
    [Parameter(Mandatory=$true)][string]$PendingDirectory,
    [switch]$CheckOnly
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\AccountMailSetup.Common.ps1"
$stage='preflight';$stopped=$false;$changed=$false;$configPath=$null;$before=$null;$after=$null
function Replace-ProtectedConfig([string]$Json) {
    $temporary=Join-Path $Root ('mail-config-'+[guid]::NewGuid().ToString('N')+'.tmp')
    $stream=[IO.File]::Open($temporary,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None);$stream.Dispose()
    Set-Acl -LiteralPath $temporary -AclObject $configAcl
    [IO.File]::WriteAllText($temporary,$Json)
    [IO.File]::Replace($temporary,$configPath,$null)
    if((Get-Acl -LiteralPath $configPath).Sddl -cne $configAcl.Sddl){throw 'Configuration ACL changed unexpectedly.'}
}
function Wait-MailHealth {
    for($attempt=0;$attempt -lt 40;$attempt++){
        $ok=$true
        foreach($endpoint in @('live','ready')){
            $expected=if($endpoint -eq 'live'){'{"status":"ok"}'}else{'{"status":"ready"}'}
            $body=& curl.exe --silent --fail --max-time 2 --cacert (Join-Path $Root 'https-public.pem') "https://localhost:7443/health/$endpoint"
            if($LASTEXITCODE -ne 0 -or $body -cne $expected){$ok=$false}
        }
        if($ok){return};Start-Sleep -Milliseconds 500
    }
    throw 'Mail-enabled backend did not become healthy.'
}
try {
    if(@(Get-ChildItem Env:|Where-Object Name -match '^(ConnectionStrings|Security|Storage|Kestrel|Discord|Bootstrap|AccountMail|PublicHosting)__').Count){throw 'Clear inherited overrides before this operation.'}
    $Root=Assert-MailSetupRoot $Root
    $PendingDirectory=[IO.Path]::GetFullPath($PendingDirectory).TrimEnd('\')
    if((Split-Path -Parent $PendingDirectory) -ine $Root -or (Split-Path -Leaf $PendingDirectory) -cnotmatch '^mail-setup-[a-f0-9]{32}$'){throw 'Pending credential must be inside this staging deployment.'}
    foreach($path in @($PendingDirectory,(Join-Path $PendingDirectory 'pending-mail.json'),(Join-Path $PendingDirectory 'provider-test.json'))){
        if(!(Test-Path -LiteralPath $path) -or ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Missing or redirected pending credential.'}
    }
    $expectedSids=@([Security.Principal.WindowsIdentity]::GetCurrent().User.Value,'S-1-5-18')
    foreach($path in @($PendingDirectory,(Join-Path $PendingDirectory 'pending-mail.json'))){
        $acl=Get-Acl -LiteralPath $path
        if(@($acl.Access|Where-Object {$_.AccessControlType -eq 'Allow' -and $_.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value -notin $expectedSids}).Count){throw 'Pending credential has unexpected readers.'}
    }
    $provider=Get-Content -LiteralPath (Join-Path $PendingDirectory 'provider-test.json') -Raw|ConvertFrom-Json
    if(!$provider.accepted -or $provider.httpStatus -lt 200 -or $provider.httpStatus -gt 299){throw 'Verify the sender/key before activation.'}
    $pending=Get-Content -LiteralPath (Join-Path $PendingDirectory 'pending-mail.json') -Raw|ConvertFrom-Json
    $configPath=Join-Path $Root 'apollo-staging.json';$configAcl=Get-Acl -LiteralPath $configPath
    $serviceSid=([Security.Principal.NTAccount]::new('NT SERVICE\ApolloLicensingStaging')).Translate([Security.Principal.SecurityIdentifier]).Value
    if(@($configAcl.Access|Where-Object {$_.AccessControlType -eq 'Allow' -and $_.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value -notin ($expectedSids+@($serviceSid))}).Count){throw 'Existing configuration has unexpected readers.'}
    $before=[IO.File]::ReadAllText($configPath)
    $after=New-PrivateMailConfiguration $before $pending
    $keys=@{};foreach($name in @('sign.pfx','encrypt.pfx','https.pfx','lease.pem')){$keys[$name]=(Get-FileHash -LiteralPath (Join-Path $Root $name)).Hash}
    $neighbors=@{};foreach($name in @('ApolloLicensingStagingDb','Cloudflared','SleetVisionUpdateStaging')){$s=Get-CimInstance Win32_Service -Filter "Name='$name'";if($s.State -ne 'Running'){throw 'Adjacent service is not running.'};$neighbors[$name]=$s.ProcessId}
    $stage='existing guarded upgrade preflight'
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\Upgrade-StagingService.ps1" -Root $Root -CandidateDirectory $CandidateDirectory -VerifiedBackup $VerifiedBackup -CheckOnly
    if($LASTEXITCODE){throw 'Guarded staging upgrade preflight failed.'}
    if($CheckOnly){Write-Output 'PASS: Protected pending credential, private mail settings and existing guarded upgrade evidence validated. No changes made.';exit 0}
    $principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if(!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator approval required.'}
    $stage='reviewed private backend upgrade'
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\Upgrade-StagingService.ps1" -Root $Root -CandidateDirectory $CandidateDirectory -VerifiedBackup $VerifiedBackup *> (Join-Path $PendingDirectory 'upgrade-status.log')
    if($LASTEXITCODE){throw 'Private upgrade did not finish; inspect its protected receipt.'}
    if([IO.File]::ReadAllText($configPath) -cne $before){throw 'Configuration changed during upgrade; do not overwrite it.'}
    $stage='activate mail configuration'
    Stop-Service ApolloLicensingStaging
    (Get-Service ApolloLicensingStaging).WaitForStatus('Stopped',[TimeSpan]::FromSeconds(30));$stopped=$true
    if([IO.File]::ReadAllText($configPath) -cne $before){throw 'Configuration changed before activation.'}
    $changed=$true;Replace-ProtectedConfig $after
    Start-Service ApolloLicensingStaging;Wait-MailHealth
    $stage='controlled mail-enabled backend restart'
    Restart-Service ApolloLicensingStaging;Wait-MailHealth
    foreach($name in $keys.Keys){if((Get-FileHash -LiteralPath (Join-Path $Root $name)).Hash -cne $keys[$name]){throw 'Key preservation verification failed.'}}
    foreach($name in $neighbors.Keys){$s=Get-CimInstance Win32_Service -Filter "Name='$name'";if($s.State -ne 'Running' -or $s.ProcessId -ne $neighbors[$name]){throw 'An adjacent service changed.'}}
    foreach($port in @(7443,15432)){$listeners=@(Get-NetTCPConnection -State Listen -LocalPort $port);if(!$listeners.Count -or @($listeners|Where-Object LocalAddress -ne '127.0.0.1').Count){throw 'Unexpected listener.'}}
    [IO.File]::WriteAllText((Join-Path $PendingDirectory 'activation.json'),(@{success=$true;restartVerified=$true;keysPreserved=$true;adjacentServicesUnchanged=$true;loopbackOnly=$true;realMailboxDeliveryVerified=$false;publicHostingEnabled=$false}|ConvertTo-Json))
    Write-Output 'SUCCESS: Private backend upgraded, mail enabled and controlled restart verified. Keys and adjacent services preserved. Real owner inbox verification is still required.'
} catch {
    Write-Output "FAILED during $stage. Credentials/error details are not printed; protected evidence retained."
    if($stopped){try{Stop-Service ApolloLicensingStaging -ErrorAction SilentlyContinue;if($changed){Replace-ProtectedConfig $before};Start-Service ApolloLicensingStaging;Wait-MailHealth;Write-Output 'Previous mail configuration restored; private backend is healthy.'}catch{Write-Output 'Inspect protected service state locally. Do not reset data or regenerate keys.'}}
    exit 1
} finally {$before=$null;$after=$null;$pending=$null;$provider=$null}
exit 0
