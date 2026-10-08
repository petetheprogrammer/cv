[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [Parameter(Mandatory=$true)][string]$CandidateDirectory,
    [Parameter(Mandatory=$true)][string]$VerifiedBackup,
    [switch]$CheckOnly
)
# One-time private -> public-ready ORIGIN transition. DNS and tunnel remain
# unchanged until the operator verifies this receipt. Existing private-only
# install/upgrade guards are deliberately not weakened or used on public config.
$ErrorActionPreference='Stop'
. "$PSScriptRoot\AccountMailSetup.Common.ps1"
. "$PSScriptRoot\PublicHostingTransition.Common.ps1"
$stage='preflight';$stopped=$false;$changed=$false;$before=$null;$after=$null
function Wait-PublicOriginHealth {
    for($i=0;$i -lt 40;$i++){
        $ok=$true
        foreach($endpoint in @('live','ready')){
            $expected=if($endpoint -eq 'live'){'{"status":"ok"}'}else{'{"status":"ready"}'}
            $body=& curl.exe --silent --fail --max-time 2 --cacert (Join-Path $Root 'https-public.pem') "https://localhost:7443/health/$endpoint"
            if($LASTEXITCODE -or $body -cne $expected){$ok=$false}
        }
        if($ok){return};Start-Sleep -Milliseconds 500
    }
    throw 'Origin did not become healthy.'
}
try {
    if(@(Get-ChildItem Env:|Where-Object Name -match '^(APOLLO_SERVER_CONFIG$|ConnectionStrings__|Security__|Storage__|Kestrel__|Discord__|Bootstrap__|AccountMail__|PublicHosting__)').Count){throw 'Clear inherited server overrides.'}
    $Root=Assert-MailSetupRoot $Root
    $VerifiedBackup=[IO.Path]::GetFullPath($VerifiedBackup).TrimEnd('\')
    if(!$VerifiedBackup.StartsWith($Root+'\backups\',[StringComparison]::OrdinalIgnoreCase)){throw 'Verified backup must be inside the protected root.'}
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\Upgrade-StagingService.ps1" -Root $Root -CandidateDirectory $CandidateDirectory -VerifiedBackup $VerifiedBackup -CheckOnly
    if($LASTEXITCODE){throw 'Existing guarded private upgrade preflight failed.'}
    $configPath=Join-Path $Root 'apollo-staging.json'
    $backupReaders=@([Security.Principal.WindowsIdentity]::GetCurrent().User.Value,'S-1-5-18')
    if(@((Get-Acl -LiteralPath $VerifiedBackup).Access|Where-Object {$_.AccessControlType -eq 'Allow' -and $_.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value -notin $backupReaders}).Count){throw 'Verified backup has unexpected readers.'}
    $expectedSids=$backupReaders+@(([Security.Principal.NTAccount]::new('NT SERVICE\ApolloLicensingStaging')).Translate([Security.Principal.SecurityIdentifier]).Value)
    if(@((Get-Acl -LiteralPath $configPath).Access|Where-Object {$_.AccessControlType -eq 'Allow' -and $_.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value -notin $expectedSids}).Count){throw 'Unexpected configuration readers.'}
    $before=[IO.File]::ReadAllText($configPath);$after=New-PublicLicensingConfiguration $before
    $candidateConfig=Join-Path $VerifiedBackup 'public-candidate.json'
    if(Test-Path -LiteralPath $candidateConfig){if([IO.File]::ReadAllText($candidateConfig) -cne $after){throw 'A different public candidate already exists.'}}
    else {[IO.File]::WriteAllText($candidateConfig,$after)}
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\Test-PublicHostingPreflight.ps1" -ConfigPath $candidateConfig -CandidateDirectory $CandidateDirectory
    if($LASTEXITCODE){throw 'Public candidate preflight failed.'}
    if(@(Get-NetTCPConnection -State Listen -LocalPort 7444 -ErrorAction SilentlyContinue).Count){throw 'Ingress port is already in use.'}
    $keys=@{};foreach($name in @('sign.pfx','encrypt.pfx','https.pfx','lease.pem')){$keys[$name]=(Get-FileHash -LiteralPath (Join-Path $Root $name)).Hash}
    $neighbors=@{};foreach($name in @('ApolloLicensingStagingDb','Cloudflared','SleetVisionUpdateStaging')){$s=Get-CimInstance Win32_Service -Filter "Name='$name'";if($s.State -ne 'Running'){throw 'Adjacent service not running.'};$neighbors[$name]=$s.ProcessId}
    $publicKey=Invoke-RestMethod -Uri https://localhost:7443/.well-known/apollo-lease-key
    if($CheckOnly){Write-Output 'PASS: Concrete protected public candidate, verified restore/rollback and preservation checks. No service, live config, DNS or tunnel change.';exit 0}
    $principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if(!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator approval required.'}
    $stage='private candidate upgrade'
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\Upgrade-StagingService.ps1" -Root $Root -CandidateDirectory $CandidateDirectory -VerifiedBackup $VerifiedBackup *> (Join-Path $VerifiedBackup 'private-upgrade-status.log')
    if($LASTEXITCODE){throw 'Guarded private upgrade failed.'}
    if([IO.File]::ReadAllText($configPath) -cne $before){throw 'Configuration changed during upgrade.'}
    $stage='enable loopback public origin'
    Stop-Service ApolloLicensingStaging
    (Get-Service ApolloLicensingStaging).WaitForStatus('Stopped',[TimeSpan]::FromSeconds(30));$stopped=$true
    if([IO.File]::ReadAllText($configPath) -cne $before){throw 'Configuration changed before activation.'}
    $changed=$true;Set-PrivateMailConfigurationFile $configPath $after
    Start-Service ApolloLicensingStaging;Wait-PublicOriginHealth
    $observed=Test-PublicLicensingOrigin (Join-Path $Root 'https-public.pem')
    if(($observed|ConvertTo-Json -Compress) -cne ($publicKey|ConvertTo-Json -Compress)){throw 'Public lease authority changed.'}
    $stage='controlled public-origin restart'
    Restart-Service ApolloLicensingStaging;Wait-PublicOriginHealth
    $null=Test-PublicLicensingOrigin (Join-Path $Root 'https-public.pem')
    foreach($name in $keys.Keys){if((Get-FileHash -LiteralPath (Join-Path $Root $name)).Hash -cne $keys[$name]){throw 'Key preservation failed.'}}
    foreach($name in $neighbors.Keys){$s=Get-CimInstance Win32_Service -Filter "Name='$name'";if($s.State -ne 'Running' -or $s.ProcessId -ne $neighbors[$name]){throw 'Adjacent service changed.'}}
    foreach($port in @(7443,7444,15432)){$listeners=@(Get-NetTCPConnection -State Listen -LocalPort $port);if(!$listeners.Count -or @($listeners|Where-Object LocalAddress -ne '127.0.0.1').Count){throw 'Unexpected listener.'}}
    [IO.File]::WriteAllText((Join-Path $VerifiedBackup 'public-origin.json'),(@{success=$true;restartVerified=$true;keysPreserved=$true;adjacentServicesUnchanged=$true;loopbackOnly=$true;ingressDeniedOwnerHealth=$true;issuer='https://api.sleetvision.com/';dnsChanged=$false;tunnelChanged=$false;offPcRecoveryVerified=$false}|ConvertTo-Json))
    Write-Output 'SUCCESS: Public-ready origin is healthy on loopback only; access boundary/restart/keys verified. DNS and tunnel were not changed.'
} catch {
    Write-Output "FAILED during $stage. Details withheld; protected recovery evidence retained."
    if($stopped){try{Stop-Service ApolloLicensingStaging -ErrorAction SilentlyContinue;if($changed){Set-PrivateMailConfigurationFile $configPath $before};Start-Service ApolloLicensingStaging;Wait-PublicOriginHealth;Write-Output 'Private configuration restored and healthy; compatible upgraded binary retained. No DNS/tunnel change.'}catch{Write-Output 'Recovery requires protected local inspection. Do not reset the database or signing keys.'}}
    exit 1
} finally {$before=$null;$after=$null;$publicKey=$null;$observed=$null}
exit 0
