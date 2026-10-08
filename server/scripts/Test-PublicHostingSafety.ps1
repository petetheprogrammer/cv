[CmdletBinding()]
param([string]$Results='artifacts/https-manual-keys/public-preflight')
$ErrorActionPreference='Stop'
$root=Join-Path ([IO.Path]::GetTempPath()) ('apollo-public-fixture-'+[guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $root
$key=Join-Path $root 'inert-key';[IO.File]::WriteAllText($key,'inert fixture, not a key')
$config=@{
    PublicHosting=@{Enabled=$true;RequireVerifiedEmail=$true;RequireOwnerMfa=$true;Host='api-staging.sleetvision.com';IngressPort=7444}
    Security=@{Issuer='https://api-staging.sleetvision.com/';SigningCertificatePath=$key;EncryptionCertificatePath=$key;LeaseKeyPath=$key}
    Kestrel=@{Endpoints=@{Admin=@{Url='https://127.0.0.1:7443'};Ingress=@{Url='https://127.0.0.1:7444'}}}
    AccountMail=@{Enabled=$true;ApiKey='fixture-never-send';DailyLimit=90}
    AllowedHosts='api-staging.sleetvision.com;localhost;127.0.0.1'
    ConnectionStrings=@{Apollo='Host=127.0.0.1;Port=15432;Database=apollo_staging;Username=fixture;Password=fixture-never-use'}
}
$count=0
$published=''
function CheckConfig([bool]$expected){
    $path=Join-Path $root ('candidate-'+$script:count+'.json')
    [IO.File]::WriteAllText($path,($config | ConvertTo-Json -Depth 8))
    $selection=@();if($published){$selection=@('-CandidateDirectory',$published)}
    $output=& powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\Test-PublicHostingPreflight.ps1" -ConfigPath $path @selection 2>&1
    if(($LASTEXITCODE -eq 0) -ne $expected -or ($output -join '') -match 'fixture-never'){throw 'Public preflight failed or disclosed fixture credentials.'}
    $script:count++
}
CheckConfig $true
$config.PublicHosting.RequireOwnerMfa=$false;CheckConfig $false;$config.PublicHosting.RequireOwnerMfa=$true
$config.PublicHosting.RequireVerifiedEmail=$false;CheckConfig $false;$config.PublicHosting.RequireVerifiedEmail=$true
$config.Kestrel.Endpoints.Ingress.Url='https://0.0.0.0:7444';CheckConfig $false;$config.Kestrel.Endpoints.Ingress.Url='https://127.0.0.1:7444'
$config.Security.Issuer='https://localhost:7443/';CheckConfig $false;$config.Security.Issuer='https://api-staging.sleetvision.com/'
$config.AllowedHosts='*';CheckConfig $false;$config.AllowedHosts='api-staging.sleetvision.com;localhost;127.0.0.1'
$config.AccountMail.Enabled=$false;CheckConfig $false;$config.AccountMail.Enabled=$true
$config.ConnectionStrings.Apollo='Host=remote.invalid;Database=fixture';CheckConfig $false
$config.ConnectionStrings.Apollo='Host=127.0.0.1;Port=15432;Database=apollo_staging;Username=fixture;Password=fixture-never-use'
$published=Join-Path $root 'published';$null=New-Item -ItemType Directory -Path $published
$defaults=Join-Path $published 'appsettings.json'
[IO.File]::WriteAllText($defaults,'{"Kestrel":{"Endpoints":{"LocalHttp":{"Url":"http://127.0.0.1:5078"}}}}')
CheckConfig $false # Renamed Admin would leave LocalHttp active after merging.
$admin=$config.Kestrel.Endpoints.Admin;$config.Kestrel.Endpoints.Remove('Admin');$config.Kestrel.Endpoints.LocalHttp=$admin
CheckConfig $true
[IO.File]::WriteAllText((Join-Path $published 'appsettings.Production.json'),'{}')
CheckConfig $false # Unreviewed environment-specific configuration is not ignored.
$null=New-Item -ItemType Directory -Force -Path $Results
[IO.File]::WriteAllText((Join-Path ([IO.Path]::GetFullPath($Results)) 'summary.json'),(@{passed=$count;failed=0;skipped=0;inertFixturesOnly=$true}|ConvertTo-Json))
Write-Output "Public hosting preflight: $count passed (inert fixtures; no deployment, credentials or database access)."
# Expected negative child-process results must not escape as the suite status
# through GitHub Actions' PowerShell LASTEXITCODE epilogue. Assertions above throw.
exit 0
