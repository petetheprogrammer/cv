param([Parameter(Mandatory=$true)][string]$BundleRoot,[ValidateRange(1,16)][int]$MaxBuildJobs=2,[string]$BuilderPython='')
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
$builder=if($BuilderPython){$BuilderPython}else{Join-Path $repo '.tools/protected-build/Scripts/python.exe'}
$runtime=Join-Path $BundleRoot 'python-runtime/python.exe'
if(!(Test-Path -LiteralPath $builder -PathType Leaf)){throw 'Prepare the protected-build venv using tools/requirements-protected-build.txt before packaging.'}
if(!(Test-Path -LiteralPath $runtime -PathType Leaf)){throw 'Prepare the portable customer runtime before embedding Apollo modules.'}
$output=Join-Path $repo ('artifacts/protected-python-build/'+[guid]::NewGuid().ToString('N'))
& $builder (Join-Path $PSScriptRoot 'build-protected-python.py') --output $output --compiler (Join-Path $repo '.deps/Qt/Tools/mingw1310_64/bin/gcc.exe') --jobs $MaxBuildJobs
if($LASTEXITCODE){throw 'Customer Python compilation failed.'}
& $builder (Join-Path $PSScriptRoot 'install-protected-python.py') --bundle $BundleRoot --compiled $output
if($LASTEXITCODE){throw 'Compiled Python staging failed.'}
& (Join-Path $PSScriptRoot 'Assert-ProtectedPythonDistribution.ps1') -BundleRoot $BundleRoot
& (Join-Path $BundleRoot 'python-runtime/apollo_python.exe') -I -B (Join-Path $repo 'tests/integration/protected_python.py') --bundle $BundleRoot
if($LASTEXITCODE){throw 'Source-free Python integration check failed.'}
& $builder (Join-Path $repo 'tests/unit/model_crypto_tests.py')
if($LASTEXITCODE){throw 'Encrypted model contract checks failed.'}
