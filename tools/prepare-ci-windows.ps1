$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo
function Check([string]$step) { if ($LASTEXITCODE -ne 0) { throw "$step failed ($LASTEXITCODE)" } }
& ./tools/Prepare-TestEnvironment.ps1 -Kind bootstrap -Destination "$repo/.tools/bootstrap"
$env:PATH = "$repo/.tools/bootstrap/Scripts;$env:PATH"
& ./tools/bootstrap.ps1
& ./tools/prepare-updater.ps1 -PackTool
& ./tools/Prepare-TestEnvironment.ps1 -Kind tests -Destination "$repo/.deps/ApolloPython"
& ./tools/Prepare-TestEnvironment.ps1 -Kind protected -Destination "$repo/.tools/protected-build"
foreach ($name in @('ApolloTraining','ApolloAnnotation')) {
    $target = Join-Path $repo ".deps/$name"
    if (Test-Path -LiteralPath $target) { throw "Refusing to replace existing test runtime: $target" }
    New-Item -ItemType Junction -Path $target -Target (Join-Path $repo '.deps/ApolloPython') | Out-Null
}
