param([string]$PythonPath = '')
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
if (!$PythonPath) { $PythonPath = Join-Path $repository '.deps/ApolloPython/Scripts/python.exe' }
$PythonPath = (Resolve-Path -LiteralPath $PythonPath).Path
@'
import struct, sys
assert sys.platform == 'win32' and struct.calcsize('P') == 8
assert sys.implementation.name == 'cpython' and (3, 11) <= sys.version_info[:2] <= (3, 13)
assert sys.prefix != sys.base_prefix, 'Use the Apollo virtual environment'
import cv2, numpy
'@ | & $PythonPath -I -
if ($LASTEXITCODE -ne 0) { throw 'Run setup-cv.ps1 first with Windows x64 Python 3.11-3.13.' }
& $PythonPath -I -m pip --isolated install --disable-pip-version-check --index-url https://pypi.org/simple --only-binary=:all: --require-hashes --no-deps -r (Join-Path $PSScriptRoot 'aim/requirements-win64.lock')
if ($LASTEXITCODE -ne 0) { throw 'Pinned aim runtime installation failed.' }
& $PythonPath -I -m pip --isolated check
if ($LASTEXITCODE -ne 0) { throw 'Aim dependency check failed.' }
$receiptDirectory = Join-Path $repository 'artifacts/aim-engine'
New-Item -ItemType Directory -Force -Path $receiptDirectory | Out-Null
& $PythonPath (Join-Path $PSScriptRoot 'aim/check_gpu.py') --output (Join-Path $receiptDirectory 'gpu-runtime.json')
if ($LASTEXITCODE -ne 0) { throw 'Actual CUDA execution did not pass; see the diagnostic output.' }
