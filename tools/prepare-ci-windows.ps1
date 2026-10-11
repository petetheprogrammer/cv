$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo
function Check([string]$step) { if ($LASTEXITCODE -ne 0) { throw "$step failed ($LASTEXITCODE)" } }
python -m venv .tools/bootstrap
Check 'Bootstrap venv'
& ./.tools/bootstrap/Scripts/python.exe -m pip install cmake==4.1.3 ninja==1.13.0
Check 'Build dependencies'
$env:PATH = "$repo/.tools/bootstrap/Scripts;$env:PATH"
& ./tools/bootstrap.ps1
& ./tools/prepare-updater.ps1 -PackTool
& ./tools/setup-cv.ps1
& ./.deps/ApolloPython/Scripts/python.exe -m pip install --index-url https://download.pytorch.org/whl/cpu --no-deps torch==2.14.0+cpu torchvision==0.29.0+cpu
Check 'CPU-only Torch'
& ./.deps/ApolloPython/Scripts/python.exe -m pip install --only-binary=:all: -r tools/test-requirements.txt
Check 'Pinned test dependencies'
python -m venv .tools/protected-build
Check 'Protected build venv'
& ./.tools/protected-build/Scripts/python.exe -m pip install --require-hashes --only-binary=:all: -r tools/requirements-protected-build.txt
Check 'Pinned protected module build dependencies'
foreach ($name in @('ApolloTraining','ApolloAnnotation')) {
    $target = Join-Path $repo ".deps/$name"
    if (Test-Path -LiteralPath $target) { throw "Refusing to replace existing test runtime: $target" }
    New-Item -ItemType Junction -Path $target -Target (Join-Path $repo '.deps/ApolloPython') | Out-Null
}
