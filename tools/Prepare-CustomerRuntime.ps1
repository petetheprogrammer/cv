param([Parameter(Mandatory=$true)][string]$Destination,[string]$Python='python', [string]$Cache='')
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
if(!$Cache){$Cache=Join-Path $repo '.deps/customer-runtime-cache'}
$destinationPath=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
if(Test-Path -LiteralPath $destinationPath){throw 'Use a new runtime directory; existing runtimes are never overwritten.'}
$null=New-Item -ItemType Directory -Path $Cache -Force
$zip=Join-Path $Cache 'python-3.12.10-embed-amd64.zip'
if(!(Test-Path -LiteralPath $zip)){
    Invoke-WebRequest -UseBasicParsing -Uri 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip' -OutFile $zip
}
if((Get-FileHash -LiteralPath $zip).Hash -cne '4ACBED6DD1C744B0376E3B1CF57CE906F9DC9E95E68824584C8099A63025A3C3'){throw 'CPython archive checksum mismatch.'}
# Use pip on the build PC only. No pip, venv paths or post-install downloads in Apollo.
& $Python -I "$repo/tools/assemble-customer-runtime.py" --archive $zip --wheels "$Cache/wheels" --check
if ($LASTEXITCODE) {
& $Python -I -m pip --isolated download --disable-pip-version-check --index-url https://pypi.org/simple --only-binary=:all: --require-hashes --no-deps `
    --platform win_amd64 --python-version 3.12 --implementation cp --abi cp312 --dest "$Cache/wheels" -r "$repo/tools/requirements-customer-runtime.lock"
if($LASTEXITCODE){throw 'Pinned runtime wheel download failed.'}
}
& $Python -I "$repo/tools/assemble-customer-runtime.py" --archive $zip --wheels "$Cache/wheels" --destination $destinationPath
if($LASTEXITCODE){throw 'Portable runtime assembly failed.'}
@'
import sys,sysconfig,cv2,numpy,onnxruntime
assert sys.version_info[:2]==(3,12)
assert sys.prefix==sys.base_prefix
assert 'CUDAExecutionProvider' in onnxruntime.get_available_providers()
print('Portable CPython / OpenCV / NumPy / ONNX CUDA imports passed')
'@ | & "$destinationPath/python.exe" -I -B -
if($LASTEXITCODE){throw 'Portable runtime imports failed.'}
Write-Output 'Portable runtime prepared. GPU execution and clean-PC acceptance are separate checks.'
