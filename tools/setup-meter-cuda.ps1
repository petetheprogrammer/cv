param([string]$PythonPath = '')
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
if (!$PythonPath) { $PythonPath = Join-Path $repository '.deps/ApolloPython/Scripts/python.exe' }
$PythonPath = (Resolve-Path -LiteralPath $PythonPath).Path
@'
import struct, sys
assert sys.platform == 'win32' and struct.calcsize('P') == 8
assert sys.implementation.name == 'cpython' and (3, 11) <= sys.version_info[:2] <= (3, 13)
assert sys.prefix != sys.base_prefix, 'Use an Apollo virtual environment'
import cv2, numpy
'@ | & $PythonPath -I -
if ($LASTEXITCODE -ne 0) { throw 'Run setup-cv.ps1 first with Windows x64 Python 3.11-3.13.' }
& $PythonPath -I -m pip --isolated install --disable-pip-version-check --index-url https://pypi.org/simple --only-binary=:all: --require-hashes --no-deps -r (Join-Path $PSScriptRoot 'cv/requirements-meter-cuda-win64.lock')
if ($LASTEXITCODE -ne 0) { throw 'Pinned CUDA meter installation failed.' }
& $PythonPath -I -m pip --isolated check
if ($LASTEXITCODE -ne 0) { throw 'CUDA meter dependency check failed.' }
@'
from pathlib import Path
import sys
import numpy as np
import cv2
sys.path.insert(0, str(Path(sys.argv[1]) / 'python'))
from apollo_cv.meter_cuda import CudaBarRails
backend = CudaBarRails()
frame = np.zeros((1080,1920,3), np.uint8)
frame[50:250, 100:103] = 255
backend.warmup(frame.shape)
actual = backend.bar_rails_mask(frame)
expected = cv2.morphologyEx(cv2.inRange(cv2.cvtColor(frame,cv2.COLOR_BGR2GRAY),90,255), cv2.MORPH_OPEN, np.ones((41,1),np.uint8), borderType=cv2.BORDER_CONSTANT, borderValue=0)
assert np.array_equal(actual,expected), 'CUDA/CPU rail mask mismatch'
print('Real CUDA meter check passed on '+backend.device_name)
backend.close()
'@ | & $PythonPath -I - $repository
if ($LASTEXITCODE -ne 0) { throw 'Actual CUDA execution failed; choose CPU processing until resolved.' }
