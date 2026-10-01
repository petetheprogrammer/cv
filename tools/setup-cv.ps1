param(
    [string]$PythonPath = 'python',
    [string]$Destination = ''
)
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
if (!$Destination) { $Destination = Join-Path $repository '.deps/ApolloPython' }
$Destination = [System.IO.Path]::GetFullPath($Destination)
$basePython = (Get-Command $PythonPath -ErrorAction Stop).Source
$identityJson = @'
import json,struct,sys,sysconfig
print(json.dumps({"major":sys.version_info.major,"minor":sys.version_info.minor,"bits":struct.calcsize("P")*8,"platform":sys.platform,"implementation":sys.implementation.name,"gilDisabled":bool(sysconfig.get_config_var("Py_GIL_DISABLED"))}))
'@ | & $basePython -I -
if ($LASTEXITCODE -ne 0) { throw 'Could not inspect the selected Python interpreter.' }
$identity = $identityJson | ConvertFrom-Json
if ($identity.platform -ne 'win32' -or $identity.implementation -ne 'cpython' -or
    $identity.major -ne 3 -or $identity.minor -lt 11 -or $identity.minor -gt 14 -or
    $identity.bits -ne 64 -or $identity.gilDisabled) {
    throw 'This pinned setup supports standard Windows x64 CPython 3.11 through 3.14. The worker API requires 3.11+; other runtimes need their own verified dependencies.'
}
$venvPython = Join-Path $Destination 'Scripts/python.exe'
if (!(Test-Path -LiteralPath $venvPython)) {
    if ((Test-Path -LiteralPath $Destination) -and
        @(Get-ChildItem -LiteralPath $Destination -Force).Count -gt 0) {
        throw 'The requested destination is nonempty and is not an Apollo Python environment.'
    }
    & $basePython -I -m venv $Destination
    if ($LASTEXITCODE -ne 0) { throw 'Could not create Apollo Python environment.' }
}
$versionJson = @'
import json,sys
print(json.dumps({"minor":sys.version_info.minor,"isolated":sys.prefix!=sys.base_prefix}))
'@ | & $venvPython -I -
if ($LASTEXITCODE -ne 0) { throw 'Existing environment Python could not start.' }
$version = $versionJson | ConvertFrom-Json
if (!$version.isolated -or $version.minor -ne $identity.minor) {
    throw 'Existing environment uses a different Python version. Select another destination instead of overwriting it.'
}

# Pinned Windows wheels, verified against the official PyPI release JSON:
# https://pypi.org/pypi/numpy/2.3.5/json
# https://pypi.org/pypi/opencv-python/4.13.0.92/json
# NumPy hashes cover standard cp311/cp312/cp313/cp314 win_amd64 wheels only.
$requirements = @'
numpy==2.3.5 --hash=sha256:a414504bef8945eae5f2d7cb7be2d4af77c5d1cb5e20b296c2c25b61dff2900c --hash=sha256:86945f2ee6d10cdfd67bcb4069c1662dd711f7e2a4343db5cecec06b87cf31aa --hash=sha256:00dc4e846108a382c5869e77c6ed514394bdeb3403461d25a829711041217d5b --hash=sha256:e6a0bc88393d65807d751a614207b7129a310ca4fe76a74e5c7da5fa5671417e
opencv-python==4.13.0.92 --hash=sha256:423d934c9fafb91aad38edf26efb46da91ffbc05f3f59c4b0c72e699720706f5
'@
$lockFile = Join-Path $Destination 'apollo-cv-requirements.txt'
[System.IO.File]::WriteAllText($lockFile, $requirements, [System.Text.UTF8Encoding]::new($false))
& $venvPython -I -m pip --isolated install --disable-pip-version-check --index-url https://pypi.org/simple --only-binary=:all: --require-hashes --no-deps --requirement $lockFile
if ($LASTEXITCODE -ne 0) { throw 'Pinned CV dependency installation failed.' }
& $venvPython -I -m pip --isolated check
if ($LASTEXITCODE -ne 0) { throw 'CV dependency consistency check failed.' }
@'
import cv2,numpy,sys
assert numpy.__version__=="2.3.5"
assert cv2.__version__=="4.13.0"
assert cv2.cvtColor(numpy.zeros((2,2,3),numpy.uint8),cv2.COLOR_BGR2GRAY).shape==(2,2)
print("Apollo CV ready: Python",sys.version.split()[0],"NumPy",numpy.__version__,"OpenCV",cv2.__version__)
'@ | & $venvPython -I -
if ($LASTEXITCODE -ne 0) { throw 'CV imports or image-operation check failed.' }
Write-Output "Interpreter: $venvPython"
Write-Output 'No camera or Titan device was opened during setup.'
