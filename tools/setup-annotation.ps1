param([string]$PythonPath = '', [switch]$DownloadModel)
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
if (!$PythonPath) { $PythonPath = Join-Path $repository '.deps/ApolloPython/Scripts/python.exe' }
$PythonPath = (Resolve-Path -LiteralPath $PythonPath).Path
& $PythonPath -c "import sys; assert sys.platform == 'win32' and sys.version_info[:2] == (3, 12), 'Use Windows Python 3.12 for the verified annotation environment'"
if ($LASTEXITCODE -ne 0) { throw 'The verified SAM 3 runtime requires Windows Python 3.12.' }
$environment = Join-Path $repository '.deps/ApolloAnnotation'
$python = Join-Path $environment 'Scripts/python.exe'
if (!(Test-Path -LiteralPath $python)) {
    & $PythonPath -m venv $environment
    if ($LASTEXITCODE -ne 0) { throw 'Could not create the annotation environment.' }
}
& $python -m pip --isolated install --disable-pip-version-check --index-url https://pypi.org/simple --extra-index-url https://download.pytorch.org/whl/cu128 --only-binary=:all: -r (Join-Path $PSScriptRoot 'annotation/requirements-win64.lock')
if ($LASTEXITCODE -ne 0) { throw 'Annotation dependencies could not be installed.' }
& $python -m pip check
if ($LASTEXITCODE -ne 0) { throw 'Annotation dependency check failed.' }
if ($DownloadModel) {
    & $python (Join-Path $PSScriptRoot 'annotation/worker.py') download --model (Join-Path $repository '.deps/models/sam3')
    if ($LASTEXITCODE -ne 0) { throw 'SAM 3 download/conversion failed; see the worker error. The configured source is the public 1038lab/sam3 repository.' }
}
