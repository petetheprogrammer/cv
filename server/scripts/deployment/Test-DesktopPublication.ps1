param([string]$Results='artifacts/verification/desktop-publication')
. "$PSScriptRoot/Desktop.Common.ps1"
$fixture=[IO.Path]::GetFullPath((Join-Path $Results ([guid]::NewGuid().ToString('N'))))
$null=New-Item -ItemType Directory -Path $fixture -Force
$script:passed=0
function Require([bool]$Value){if(!$Value){throw 'Desktop publication assertion failed.'}}
function Reject([scriptblock]$Body){$rejected=$false;try{$null=& $Body}catch{$rejected=$true};Require $rejected}
function Check([string]$Name,[scriptblock]$Body){& $Body;$script:passed++;Write-Output "PASS: $Name"}
# Ephemeral software ECDSA key; no persisted publisher key or real network/service use.
$signer=[Security.Cryptography.ECDsaCng]::new(256);$signer.HashAlgorithm=[Security.Cryptography.CngAlgorithm]::Sha256
$blob=$signer.Key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
$prefix=for($i=0;$i -lt 54;$i+=2){[Convert]::ToByte('3059301306072a8648ce3d020106082a8648ce3d03010703420004'.Substring($i,2),16)}
$pin=[Convert]::ToBase64String([byte[]]($prefix+$blob[8..71]))
$settings=[pscustomobject]@{publicSpki=$pin;manifestUrl='https://updates.example.test/manifest.json';port=5090;publications=(Join-Path $fixture 'releases');originConfig=(Join-Path $fixture 'origin.json')}
$null=New-Item -ItemType Directory -Path $settings.publications
function NewPublication([string]$Name,[long]$Sequence,[long]$Expiry=0){
    $folder=Join-Path $fixture $Name;$null=New-Item -ItemType Directory -Path $folder
    $package='ApolloProject.Apollo-0.4.1-beta-full.nupkg'
    [IO.File]::WriteAllText((Join-Path $folder $package),'inert package');[IO.File]::WriteAllText((Join-Path $folder 'ApolloProject.Apollo-beta-Setup.exe'),'inert setup')
    $now=[DateTimeOffset]::UtcNow.ToUnixTimeSeconds();if(!$Expiry){$Expiry=$now+3600}
    $value=@{schema=1;channel='beta';packageId='ApolloProject.Apollo';platform='win-x64';version='0.4.1';sequence=$Sequence;published=$now-5;expires=$Expiry;notes=@('Fixture');
        artifact=@{fileName=$package;url='https://updates.example.test/'+$package;size=13;sha256=(Get-FileHash (Join-Path $folder $package)).Hash.ToLowerInvariant();sha1=('a'*40)}}
    $payload=[Text.Encoding]::UTF8.GetBytes(($value | ConvertTo-Json -Depth 10 -Compress))
    $signature=$signer.SignData([byte[]]([Text.Encoding]::UTF8.GetBytes("apollo-update-v1`n")+$payload))
    Write-DeploymentJson (Join-Path $folder 'manifest.json') @{payload=[Convert]::ToBase64String($payload);signature=[Convert]::ToBase64String($signature)}
    $files=@('manifest.json',$package,'ApolloProject.Apollo-beta-Setup.exe') | ForEach-Object {@{file=$_;size=(Get-Item (Join-Path $folder $_)).Length;sha256=(Get-FileHash (Join-Path $folder $_)).Hash.ToLowerInvariant()}}
    Write-DeploymentJson (Join-Path $folder 'publication.json') @{schema=2;privateTest=$false;unsignedBeta=$true;files=@($files)}
    return $folder
}
function NewRequest([string]$Folder){
    return [pscustomobject]@{schema=1;hostId='primary';action='publish';version='0.4.1';approvalRun='200';commit=('a'*40);verificationRun='100';releaseId='30';candidateSha256=('b'*64);
        manifestSha256=(Get-FileHash (Join-Path $Folder 'manifest.json')).Hash.ToLowerInvariant();timing='now';notBefore='';windowStart='02:00';windowEnd='03:00';timeZone='Eastern Standard Time';days=@('Sunday')}
}
try{
    $old=NewPublication 'old' 1;$next=NewPublication 'next' 2;$request=NewRequest $next
    Check 'Real ECDSA signature and all publication hashes pass' {Assert-DesktopRequest $request;$null=Assert-DesktopPublication $next $settings $request}
    Check 'Changed signature and expired metadata fail' {
        $bad=NewPublication 'bad' 3
        $envelope=Get-Content (Join-Path $bad 'manifest.json') -Raw | ConvertFrom-Json
        $bytes=[Convert]::FromBase64String($envelope.signature);$bytes[0]=$bytes[0] -bxor 1;$envelope.signature=[Convert]::ToBase64String($bytes)
        Write-DeploymentJson (Join-Path $bad 'manifest.json') $envelope
        Reject {Get-DesktopManifest (Join-Path $bad 'manifest.json') $pin $settings.manifestUrl}
        $expired=NewPublication 'expired' 3 ([DateTimeOffset]::UtcNow.ToUnixTimeSeconds()-1)
        Reject {Get-DesktopManifest (Join-Path $expired 'manifest.json') $pin $settings.manifestUrl}
    }
    Check 'Tampered setup and wrong compiled feed are rejected' {
        $changed=NewPublication 'changed' 3;[IO.File]::AppendAllText((Join-Path $changed 'ApolloProject.Apollo-beta-Setup.exe'),'changed')
        Reject {Assert-DesktopPublication $changed $settings (NewRequest $changed)}
        Reject {Get-DesktopManifest (Join-Path $next 'manifest.json') $pin 'https://other.example.test/manifest.json'}
    }
    Check 'Approval provenance rejects legacy workflow and non-owner reruns' {
        $config=[pscustomobject]@{repository='owner/repo';owner='owner'}
        $run=[pscustomobject]@{path='.github/workflows/desktop-releases.yml';event='workflow_dispatch';head_branch='main';head_repository=@{full_name='owner/repo'};actor=@{login='owner'};triggering_actor=@{login='owner'};status='completed';conclusion='success'}
        Assert-DesktopApproval $run $config;$run.path='.github/workflows/host-operations.yml';Reject {Assert-DesktopApproval $run $config}
        $run.path='.github/workflows/desktop-releases.yml';$run.triggering_actor.login='stranger';Reject {Assert-DesktopApproval $run $config}
    }
    Check 'Eastern scheduling, pause and unrecognized controls fail closed' {
        $window=NewRequest $next;$window.timing='window';$window.days=@('Saturday')
        Require (Test-DeploymentDue (ConvertTo-DesktopSchedule $window) $false ([DateTimeOffset]'2026-10-10T06:30:00Z'))
        Require (!(Test-DeploymentDue (ConvertTo-DesktopSchedule $window) $true ([DateTimeOffset]'2026-10-10T06:30:00Z')))
        $window.action='shell';Reject {Assert-DesktopRequest $window}
        $window=NewRequest $next;$window | Add-Member command 'whoami';Reject {Assert-DesktopRequest $window}
    }
    # Inert service adapter: exercise the production copy/journal/state transitions.
    $script:switches=0;$script:failNew=$false
    function Test-DesktopOrigin($Settings,$ManifestHash){return $true}
    function Set-DesktopOriginConfig($Settings,$Config){$script:switches++;Write-DeploymentJson $Settings.originConfig $Config}
    function Wait-DesktopOrigin($Settings,$Hash){if($script:failNew -and $Hash -eq $request.manifestSha256){throw 'DESKTOP_HEALTH'}}
    function State {
        return [pscustomobject]@{published=[pscustomobject]@{sequence=1;version='0.4.1'};pending=[pscustomobject]@{request=$request;directory=$next};paused=$false;phase='queued';reason='';lastFailure=$null}
    }
    function ResetOrigin {Write-DeploymentJson $settings.originConfig @{root=$old;port=5090;allowUnsignedBeta=$true}}
    Check 'Approval changed immediately before switch leaves service untouched' {
        ResetOrigin;$state=State;$before=$script:switches;$result=Invoke-DesktopPublish $settings $state $fixture {return $false}
        Require ($null -eq $result -and $script:switches -eq $before -and $null -ne $state.pending)
    }
    Check 'Health failure restores previous publication and preserves pending review' {
        ResetOrigin;$state=State;$script:failNew=$true;Reject {Invoke-DesktopPublish $settings $state $fixture {return $true}}
        Require ((Get-Content $settings.originConfig -Raw | ConvertFrom-Json).root -eq $old)
        Require ($state.published.sequence -eq 1 -and $null -ne $state.pending)
        Require (!(Test-Path (Join-Path $fixture 'desktop-transaction.json')));$script:failNew=$false
    }
    Check 'Successful publication commits durable state and rejects replay' {
        ResetOrigin;$state=State;$result=Invoke-DesktopPublish $settings $state $fixture {return $true}
        Require ($result.sequence -eq 2 -and $null -eq $state.pending)
        Require ((Get-Content (Join-Path $fixture 'state.json') -Raw | ConvertFrom-Json).published.sequence -eq 2)
        $state.pending=[pscustomobject]@{request=$request;directory=$next};Reject {Invoke-DesktopPublish $settings $state $fixture {return $true}}
    }
    Check 'Interrupted switch recovers before a fresh approval can publish' {
        Write-DeploymentJson (Join-Path $fixture 'desktop-transaction.json') @{previousConfig=@{root=$old;port=5090;allowUnsignedBeta=$true};previousHash=(Get-FileHash (Join-Path $old 'manifest.json')).Hash.ToLowerInvariant()}
        Restore-DesktopSwitch $settings (Join-Path $fixture 'desktop-transaction.json')
        Require ((Get-Content $settings.originConfig -Raw | ConvertFrom-Json).root -eq $old)
    }
    Write-Output "$script:passed desktop publication checks passed; no real service, credential or network was used."
}finally{$signer.Dispose()}
$global:LASTEXITCODE=0
