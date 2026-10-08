[CmdletBinding()]
param([string]$Results='artifacts/verification/public-transition')
$ErrorActionPreference='Stop'
. "$PSScriptRoot\PublicHostingTransition.Common.ps1"
$source=@{
    PublicHosting=@{Enabled=$false};Bootstrap=$null
    Security=@{Issuer='https://localhost:7443/';SigningCertificatePath='D:\fixture\sign.pfx';EncryptionCertificatePath='D:\fixture\encrypt.pfx';LeaseKeyPath='D:\fixture\lease.pem';LeaseSeconds=900;CertificatePassword='inert-not-a-secret'}
    AccountMail=@{Enabled=$true;ApiKey='inert-not-a-secret';From='accounts@example.test';DailyLimit=90}
    Kestrel=@{Endpoints=@{Https=@{Url='https://127.0.0.1:7443';Certificate=@{Path='D:\fixture\https.pfx';Password='inert-not-a-secret'}}}}
    ConnectionStrings=@{Apollo='Host=127.0.0.1;Port=15432;Database=apollo_staging;Username=fixture;Password=inert'}
    Storage=@{ArtifactRoot='D:\fixture\packages'};Discord=@{Enabled=$false;ClientSecret='inert'};AllowedHosts='localhost;127.0.0.1';Logging=@{LogLevel=@{Default='Warning'}}
}
$count=0
function Check([bool]$ok,[string]$message){if(!$ok){throw $message};$script:count++}
$json=$source|ConvertTo-Json -Depth 32
$candidate=New-PublicLicensingConfiguration $json|ConvertFrom-Json
Check ($candidate.Security.Issuer -ceq 'https://api.sleetvision.com/' -and $candidate.AllowedHosts -ceq 'api.sleetvision.com;localhost;127.0.0.1') 'Issuer/host boundary changed.'
Check ($candidate.PublicHosting.Enabled -and $candidate.PublicHosting.RequireOwnerMfa -and $candidate.PublicHosting.RequireVerifiedEmail -and $candidate.PublicHosting.IngressPort -eq 7444) 'Required protections absent.'
Check ($candidate.Kestrel.Endpoints.Https.Url -ceq 'https://127.0.0.1:7443' -and $candidate.Kestrel.Endpoints.Ingress.Url -ceq 'https://127.0.0.1:7444') 'Listener exposure, source name changed or missing separation.'
foreach($endpoint in @($candidate.Kestrel.Endpoints.Https,$candidate.Kestrel.Endpoints.Ingress)){
    Check (($endpoint.Certificate|ConvertTo-Json -Compress) -ceq (($json|ConvertFrom-Json).Kestrel.Endpoints.Https.Certificate|ConvertTo-Json -Compress)) 'Origin TLS material changed.'
}
foreach($name in @('AccountMail','ConnectionStrings','Storage','Discord','Logging')){
    Check (($candidate.$name|ConvertTo-Json -Depth 32 -Compress) -ceq (($json|ConvertFrom-Json).$name|ConvertTo-Json -Depth 32 -Compress)) 'Unrelated configuration changed.'
}
$security=$candidate.Security;$security.Issuer='https://localhost:7443/'
Check (($security|ConvertTo-Json -Compress) -ceq (($json|ConvertFrom-Json).Security|ConvertTo-Json -Compress)) 'Signing keys or licensing policy changed.'
foreach($mutation in @(
    {$args[0].PublicHosting.Enabled=$true},
    {$args[0].Bootstrap=@{OwnerEmail='fixture@example.test'}},
    {$args[0].AccountMail.Enabled=$false},
    {$args[0].Kestrel.Endpoints.Https.Url='https://0.0.0.0:7443'},
    {$args[0].Security.Issuer='https://other.invalid/'},
    {$args[0].Kestrel.Endpoints.Https.Certificate.Path=''},
    {$args[0].Kestrel.Endpoints=[pscustomobject]@{Ingress=$args[0].Kestrel.Endpoints.Https}},
    {$args[0].ConnectionStrings.Apollo='Host=remote;Port=15432;Database=apollo_staging'}
)){
    $fixture=$json|ConvertFrom-Json;& $mutation $fixture;$rejected=$false
    try {$null=New-PublicLicensingConfiguration ($fixture|ConvertTo-Json -Depth 32)}catch{$rejected=$true}
    Check $rejected 'Unsafe source configuration accepted.'
}
$null=New-Item -ItemType Directory -Force -Path $Results
[IO.File]::WriteAllText((Join-Path ([IO.Path]::GetFullPath($Results)) 'summary.json'),(@{passed=$count;failed=0;skipped=0;inertFixturesOnly=$true;servicesChanged=$false}|ConvertTo-Json))
Write-Output "Public transition: $count passed (inert configuration only; no service, database, DNS or tunnel changes)."
exit 0
