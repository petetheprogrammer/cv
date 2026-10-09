$ErrorActionPreference='Stop'
. "$PSScriptRoot/Staging.Common.ps1"
$checks=0
function Check([bool]$Condition,[string]$Message) { if(!$Condition){throw $Message}; $script:checks++ }
function Reject([scriptblock]$Action) { $failed=$false; try{& $Action | Out-Null}catch{$failed=$true}; Check $failed 'An unsafe staging input was accepted.' }
foreach($file in Get-ChildItem -LiteralPath $PSScriptRoot -Filter '*.ps1') {
    $tokens=$null; $errors=$null
    [void][Management.Automation.Language.Parser]::ParseFile($file.FullName,[ref]$tokens,[ref]$errors)
    Check (!$errors.Count) ('PowerShell parse error: '+$file.Name)
}
$temp=Join-Path ([IO.Path]::GetTempPath()) ('apollo-staging-fixture-'+[guid]::NewGuid().ToString('N'))
$root=Join-Path $temp 'stage & fixture'
$release=Join-Path $root 'releases\existing'
foreach($path in @($release,(Join-Path $root 'pgdata'),(Join-Path $root 'packages'),(Join-Path $root 'cookie-keys'))){New-Item -ItemType Directory -Path $path -Force | Out-Null}
foreach($name in @('sign.pfx','encrypt.pfx','lease.pem','https.pfx','https-public.pem')){[IO.File]::WriteAllText((Join-Path $root $name),'inert fixture, not a key')}
[IO.File]::WriteAllText((Join-Path $release 'Apollo.Server.exe'),'inert fixture, never executed')
[IO.File]::WriteAllText((Join-Path $root 'pgdata\PG_VERSION'),'17')
$config=@{ConnectionStrings=@{Apollo='Host=127.0.0.1;Port=15432;Database=apollo_staging;Username=apollo_staging;Password=fixture-secret-marker'};
    Kestrel=@{Endpoints=@{Https=@{Url='https://127.0.0.1:7443';Certificate=@{Path=(Join-Path $root 'https.pfx')}}}};
    Storage=@{ArtifactRoot=(Join-Path $root 'packages')};Security=@{SigningCertificatePath=(Join-Path $root 'sign.pfx');EncryptionCertificatePath=(Join-Path $root 'encrypt.pfx');LeaseKeyPath=(Join-Path $root 'lease.pem')}}
$configPath=Join-Path $root 'apollo-staging.json'
function SaveConfig { [IO.File]::WriteAllText($configPath,($config | ConvertTo-Json -Depth 8)) }
SaveConfig
$plan=Get-StagingPlan $root $release
Check ($plan.Port -eq 15432 -and $plan.HttpsPort -eq 7443) 'Valid loopback fixture not preserved.'
Check (($plan | ConvertTo-Json) -notmatch 'fixture-secret-marker|Password') 'Plan exposed credentials.'
$xml=& "$PSScriptRoot/New-StagingServiceXml.ps1" -Plan $plan -InstallDirectory 'C:\Program Files\Apollo Fixture'
$db=[xml]$xml.Database; $app=[xml]$xml.Backend
Check ($app.service.executable -eq $plan.Exe) 'XML paths were not safely escaped.'
Check ($db.service.startarguments -match '-h 127\.0\.0\.1 -p 15432') 'PostgreSQL listener is not pinned to loopback staging port.'
Check ($db.service.stopexecutable.EndsWith('pg_ctl.exe') -and $db.service.stoparguments -match '-m fast -w -t 60 stop') 'Database shutdown must be graceful.'
Check ($app.service.env[0].value -eq $plan.Config) 'Original protected configuration was not retained.'
Check ($xml.Database -notmatch 'initdb|--initialize|password|download|<interactive' -and $xml.Backend -notmatch 'fixture-secret-marker|--initialize|<download|<interactive') 'Service XML has unsafe initialization or secret values.'
Check ($db.service.startmode -eq 'Manual' -and $app.service.startmode -eq 'Manual') 'Install must not start before verified handoff.'
Check ($app.service.log.keepFiles -eq '5' -and $db.service.log.sizeThreshold -eq '10240') 'Service logs must be bounded.'
foreach($bad in @('relative','C:relative','\\server\share','C:\bad%PATH%','C:\bad"path',"C:\bad`npath")){Reject {Assert-StagingPath $bad}}
$original=$config.ConnectionStrings.Apollo
foreach($bad in @('Host=0.0.0.0;Port=15432;Database=apollo_staging;Username=apollo_staging',
    'Host=127.0.0.1;Port=5432;Database=apollo_staging;Username=apollo_staging',
    'Host=127.0.0.1;Port=15432;Database=bad-name;Username=apollo_staging')) {
    $config.ConnectionStrings.Apollo=$bad; SaveConfig; Reject {Get-StagingPlan $root $release}
}
$config.ConnectionStrings.Apollo=$original
foreach($bad in @('http://127.0.0.1:7443','https://0.0.0.0:7443','https://example.com:7443')) {
    $config.Kestrel.Endpoints.Https.Url=$bad; SaveConfig; Reject {Get-StagingPlan $root $release}
}
$config.Kestrel.Endpoints.Https.Url='https://127.0.0.1:7443'; SaveConfig
Reject {Get-StagingPlan $root $root}
$junction=Join-Path $temp 'redirected'
New-Item -ItemType Junction -Path $junction -Target $root | Out-Null
Reject {Get-StagingPlan $junction (Join-Path $junction 'releases\existing')}
[IO.File]::WriteAllText((Join-Path $root 'pgdata\PG_VERSION'),'16')
Reject {Get-StagingPlan $root $release}
$before=@([pscustomobject]@{Table='fixture';Rows=1;Fingerprint='a'})
Assert-StagingRowsEqual $before $before; $checks++
Reject {Assert-StagingRowsEqual $before @()}
Reject {Assert-StagingRowsEqual $before @([pscustomobject]@{Table='fixture';Rows=1;Fingerprint='changed'})}
$binary=& "$PSScriptRoot/Get-WinSW.ps1"
$probe=Join-Path $temp 'wrapper-probe.exe'
Copy-Item -LiteralPath $binary -Destination $probe
[IO.File]::WriteAllText((Join-Path $temp 'wrapper-probe.xml'),'<service><id>ApolloInertProbe</id><name>ApolloInertProbe</name><executable>unused.exe</executable></service>')
$version=& $probe version
Check ($LASTEXITCODE -eq 0 -and $version -match '2\.12\.0') 'Pinned official WinSW version check failed.'
$getPin=[regex]::Match((Get-Content -Raw "$PSScriptRoot/Get-WinSW.ps1"),"expected='([a-f0-9]{64})'").Groups[1].Value
$installPin=[regex]::Match((Get-Content -Raw "$PSScriptRoot/Install-StagingServices.ps1"),"expected='([a-f0-9]{64})'").Groups[1].Value
Check ($getPin -and $getPin -eq $installPin) 'Download/install WinSW checksum pins differ.'
Write-Output "PASS: $checks staging operations checks; temporary inert settings only, no services or databases changed."
