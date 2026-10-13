param([string]$OutputDirectory='artifacts/staging-service-preflight')
$ErrorActionPreference='Stop'
$repo=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw 'Use a new test fixture directory.' }
$root=Join-Path $output 'staging'
$release=Join-Path $root 'releases\fixture'
$pg=Join-Path $output 'postgres'
foreach ($directory in @($release,"$root\pgdata","$root\packages","$root\cookie-keys","$pg\bin")) { New-Item -ItemType Directory -Path $directory -Force | Out-Null }
foreach ($file in @("$release\Apollo.Server.exe","$release\Microsoft.Extensions.Hosting.WindowsServices.dll","$pg\bin\pg_ctl.exe","$pg\bin\postgres.exe","$root\sign.pfx","$root\encrypt.pfx","$root\https.pfx","$root\lease.pem","$root\https-public.pem")) { [IO.File]::WriteAllText($file,'inert fixture; never executed') }
[IO.File]::WriteAllText("$root\pgdata\PG_VERSION",'17')
$config=@{
    ConnectionStrings=@{Apollo='Host=127.0.0.1;Port=15432;Database=apollo_staging;Username=fixture;Password=not-a-secret'}
    Kestrel=@{Endpoints=@{Https=@{Url='https://127.0.0.1:7443';Certificate=@{Path="$root\https.pfx"}}}}
    Security=@{Issuer='https://localhost:7443/';SigningCertificatePath="$root\sign.pfx";EncryptionCertificatePath="$root\encrypt.pfx";LeaseKeyPath="$root\lease.pem"}
    Storage=@{ArtifactRoot="$root\packages"}
}
$results=@()
function Test-Case([string]$Name,[bool]$Expected,[string]$SelectedRelease=$release) {
    [IO.File]::WriteAllText("$root\apollo-staging.json",($config | ConvertTo-Json -Depth 8))
    $before=(Get-FileHash "$root\apollo-staging.json").Hash
    $message=& powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\Install-StagingServices.ps1" -Root $root -ReleaseDirectory $SelectedRelease -PostgresRoot $pg -CheckOnly
    $success=$LASTEXITCODE -eq 0
    if ($success -ne $Expected -or $before -ne (Get-FileHash "$root\apollo-staging.json").Hash) { throw "FAILED: $Name" }
    if (($message -join '') -match 'not-a-secret') { throw 'Configuration leaked into output.' }
    $script:results+=@{name=$Name;passed=$true}
    Write-Output "PASS: $Name"
}
Test-Case 'Valid existing local deployment; no mutation' $true
$config.Kestrel.Endpoints.Https.Url='https://0.0.0.0:7443'
Test-Case 'Reject public listener' $false
$config.Kestrel.Endpoints.Https.Url='https://127.0.0.1:7443'
$config.Kestrel.Endpoints.Extra=@{Url='http://localhost:9999'}
Test-Case 'Reject additional listener' $false
$config.Kestrel.Endpoints.Remove('Extra')
$config.ConnectionStrings.Apollo='Host=remote.invalid;Port=15432;Database=apollo_staging'
Test-Case 'Reject remote database' $false
$config.ConnectionStrings.Apollo='Host=127.0.0.1;Port=5432;Database=apollo_staging'
Test-Case 'Reject older database port' $false
$config.ConnectionStrings.Apollo='Host=127.0.0.1;Port=15432;Database=apollo_staging'
Test-Case 'Reject release outside staging' $false $pg
$config.Security.LeaseKeyPath="$root\missing.pem"
Test-Case 'Reject missing existing key; never generate replacement' $false
$config.Security.LeaseKeyPath="$root\lease.pem"
$config.Storage.ArtifactRoot=$pg
Test-Case 'Reject writable storage outside staging' $false
$config.Storage.ArtifactRoot="$root\packages"
[IO.File]::WriteAllText("$root\pgdata\PG_VERSION",'16')
Test-Case 'Reject mismatched cluster version' $false
[IO.File]::WriteAllText("$root\pgdata\PG_VERSION",'17')
$junction=Join-Path $root 'releases\redirected'
try {
    New-Item -ItemType Junction -Path $junction -Target $release | Out-Null
    Test-Case 'Reject redirected release junction' $false $junction
} finally {
    # Preserve inert evidence, but never leave a link for the next checkout.
    # Remove only our exact junction, without following or deleting its target.
    if (Test-Path -LiteralPath $junction) {
        $item=Get-Item -LiteralPath $junction -Force
        if ($item.FullName -ine [IO.Path]::GetFullPath($junction) -or $item.LinkType -ne 'Junction' -or
            @($item.Target).Count -ne 1 -or [IO.Path]::GetFullPath($item.Target[0]) -ine [IO.Path]::GetFullPath($release)) {
            throw 'Test junction changed; refusing cleanup of an unexpected path.'
        }
        [IO.Directory]::Delete($item.FullName,$false)
    }
}
# Keep these tiny inert fixtures as evidence; no real service/database is touched.
[IO.File]::WriteAllText((Join-Path $output 'results.json'),(@{passed=$results.Count;failed=0;skipped=0;tests=$results} | ConvertTo-Json -Depth 5))
Write-Output ("{0} passed; 0 failed; 0 skipped. No services installed or real deployment changed." -f $results.Count)
# All negative-case exit codes were asserted above; the suite itself succeeded.
exit 0
