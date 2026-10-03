param(
    [Parameter(Mandatory=$true)][string]$VerifiedArchive,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-f0-9]{40}$')][string]$Commit,
    [Parameter(Mandatory=$true)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version,
    [Parameter(Mandatory=$true)][string[]]$Notes,
    [Parameter(Mandatory=$true)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$archive = (Resolve-Path -LiteralPath $VerifiedArchive).Path
if ([IO.Path]::GetFileName($archive) -ne "Apollo-$Commit.zip") { throw 'Use the exact commit-addressed ZIP from verification.' }
$receipt = Get-Content -Raw -LiteralPath ([IO.Path]::ChangeExtension($archive, 'json')) | ConvertFrom-Json
if ($receipt.commit -ne $Commit -or $receipt.sha256 -ne (Get-FileHash -LiteralPath $archive).Hash.ToLowerInvariant()) { throw 'Verified archive receipt/checksum mismatch.' }
if ($Notes.Count -lt 1 -or $Notes.Count -gt 2 -or @($Notes | Where-Object { !$_.Trim() -or $_.Length -gt 200 -or $_ -match '[\r\n]' }).Count) { throw 'Provide one or two short, single-line release notes.' }
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw 'Release candidates are immutable. Choose a new output directory.' }
New-Item -ItemType Directory -Path $output | Out-Null
Expand-Archive -LiteralPath $archive -DestinationPath "$output/staging"
$bundle = "$output/staging/Apollo"
$policy = Get-Content -Raw -LiteralPath "$bundle/distribution-policy.json" | ConvertFrom-Json
if ($policy.ownerDevelopment -ne $false) { throw 'Owner development files may never be packaged.' }
$build = Get-Content -Raw -LiteralPath "$bundle/update-config.json" | ConvertFrom-Json
if ($build.version -ne $Version -or $build.channel -ne 'stable') { throw 'Package version/channel must match the compiled desktop.' }
if ((Get-FileHash -LiteralPath "$bundle/velopack_libc_win_x64_msvc.dll").Hash.ToLowerInvariant() -ne '3387c5f362501374b2f2d942466c3ec565ac573ec24e3d6e7679c0b8e7828b12') { throw 'Update runtime mismatch.' }
$vpk = Join-Path $repo '.deps/velopack/1.2.161/vpk/tools/net10.0/any/vpk.dll'
if (!(Test-Path -LiteralPath $vpk)) { throw 'Run tools/prepare-updater.ps1 -PackTool first.' }
[IO.File]::WriteAllText("$output/notes.md", (($Notes | ForEach-Object { '- ' + $_ }) -join "`n"))
[IO.File]::WriteAllText("$output/notes.json", (ConvertTo-Json -InputObject @($Notes)))
& dotnet $vpk pack --packId ApolloProject.Apollo --packVersion $Version --packDir $bundle --mainExe Apollo.exe --packTitle Apollo --channel stable --runtime win-x64 --delta None --icon "$repo/assets/branding/apollo.ico" --releaseNotes "$output/notes.md" --outputDir "$output/packages"
if ($LASTEXITCODE -ne 0) { throw 'Updater packaging failed.' }
$packages = @(Get-ChildItem -LiteralPath "$output/packages" -File | ForEach-Object { @{file=$_.Name;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant()} })
[IO.File]::WriteAllText("$output/candidate.json", (@{commit=$Commit;version=$Version;files=$packages;publicRelease=$false;customerReleaseReady=$false;notes=$Notes} | ConvertTo-Json -Depth 4))
Write-Output "Local release candidate prepared at $output. Nothing was signed or published. Existing owner promotion and customer-readiness gates still apply."
