param(
    [Parameter(Mandatory=$true)][string]$FixtureDirectory,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-z0-9][a-z0-9-]{0,62}$')][string]$AccessTeam,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-f0-9]{64}$')][string]$AccessAudience
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$source = (Resolve-Path -LiteralPath $FixtureDirectory).Path
$root = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $root) { throw 'Use a new isolated test directory.' }
$configuration = Get-Content -Raw -LiteralPath "$source/test-config.json" | ConvertFrom-Json
if (!$configuration.spki -or !(Test-Path -LiteralPath "$source/publication/manifest.json")) { throw 'The previously published, signed harmless fixture is required.' }
$portable = @(Get-ChildItem -LiteralPath "$source/releases-1.0.0" -Filter '*Portable.zip')
if ($portable.Count -ne 1) { throw 'Initial harmless fixture portable package is missing.' }
& "$repo/tools/prepare-update-access.ps1"
New-Item -ItemType Directory -Path $root | Out-Null
Expand-Archive -LiteralPath $portable[0].FullName -DestinationPath "$root/install"
# Replace only the isolated fixture's initial runner with the newly tested code.
# Never run/install Apollo's customer Setup, modify its working copy, or publish.
Copy-Item -LiteralPath "$repo/build/update_fixture.exe" -Destination "$root/install/current/Apollo.exe"
Copy-Item -LiteralPath "$repo/.deps/cloudflared/2026.9.3/cloudflared-access.exe" -Destination "$root/install/current"
New-Item -ItemType Directory -Path "$root/user-data" | Out-Null
[IO.File]::WriteAllText("$root/user-data/settings.ini", "[fixture]`nkeep=true`n")
[IO.File]::WriteAllText("$root/user-data/model.pt", 'Inert model preservation sentinel')
$before = Get-FileHash -LiteralPath "$root/user-data/settings.ini","$root/user-data/model.pt"
$config = @{manifest='https://updates-staging.sleetvision.com/manifest.json';spki=$configuration.spki;mode='apply';evidence='apply.json';accessTeam=$AccessTeam;accessAudience=$AccessAudience}
[IO.File]::WriteAllText("$root/test-config.json", ($config | ConvertTo-Json))
Write-Output 'In the private update test window, choose Sign in for private updates. Complete browser sign-in directly; never copy tokens/codes into the terminal or chat.'
$process = Start-Process -FilePath "$root/install/current/Apollo.exe" -PassThru
if (!$process.WaitForExit(310000)) { throw 'Interactive fixture is still running; close its window normally. No success recorded.' }
if ($process.ExitCode -ne 0) { throw 'Private HTTPS fixture failed. Inspect the bounded apply.json state; no credentials are recorded there.' }
$deadline = [DateTime]::UtcNow.AddSeconds(45)
do {
    Start-Sleep -Milliseconds 300
    $result = Get-Content -Raw -LiteralPath "$root/apply.json" | ConvertFrom-Json
} while ($result.state -ne 'updated-and-restarted' -and [DateTime]::UtcNow -lt $deadline)
if ($result.state -ne 'updated-and-restarted' -or $result.version -ne '1.0.1') { throw 'Authenticated HTTPS fixture did not update/restart.' }
foreach ($file in $before) { if ((Get-FileHash -LiteralPath $file.Path).Hash -ne $file.Hash) { throw 'Fixture user data changed.' } }
[IO.File]::WriteAllText("$root/summary.json", (@{passed=$true;transport='HTTPS';access='interactive-owner';from='1.0.0';to='1.0.1';signedManifestVerified=$true;packageHashVerified=$true;restart=$true;userDataPreserved=$true;customerInstallerValidated=$false} | ConvertTo-Json))
Write-Output 'Private HTTPS update verified: signed manifest, authenticated package, checksum, isolated replacement/restart and user-data preservation. This is not customer Setup acceptance.'
