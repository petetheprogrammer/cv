param(
    [Parameter(Mandatory)][ValidateSet('bootstrap','tests','protected')][string]$Kind,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
function Check([string]$step) { if ($LASTEXITCODE -ne 0) { throw "$step failed ($LASTEXITCODE)" } }
python -m venv $Destination
Check 'Create test environment'
$python = Join-Path $Destination 'Scripts/python.exe'
switch ($Kind) {
    bootstrap {
        & $python -m pip install cmake==4.1.3 ninja==1.13.0 -r "$repo/tools/bootstrap-requirements.txt"
        Check 'Build dependencies'
    }
    tests {
        & "$repo/tools/setup-cv.ps1" -Destination $Destination
        & $python -m pip install --index-url https://download.pytorch.org/whl/cpu --no-deps torch==2.14.0+cpu torchvision==0.29.0+cpu
        Check 'CPU-only Torch'
        & $python -m pip install --only-binary=:all: -r "$repo/tools/test-requirements.txt"
        Check 'Pinned test dependencies'
    }
    protected {
        & $python -m pip install --require-hashes --only-binary=:all: -r "$repo/tools/requirements-protected-build.txt"
        Check 'Pinned protected module build dependencies'
    }
}
& $python -m pip check
Check 'Environment consistency'
