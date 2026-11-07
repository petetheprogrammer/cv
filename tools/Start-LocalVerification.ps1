[CmdletBinding()]
param([string]$Source = '', [switch]$NoBrowser, [switch]$Plan, [string]$CustomerModels = '',
      [ValidateSet('Development','Release')][string]$Mode = 'Development',
      [ValidateSet('All','Python','Desktop','Backend')][string]$Scope = 'All',
      [ValidateSet('Fast','Serial')][string]$Performance = 'Fast',
      [string[]]$PythonTest = @(), [string]$CTestRegex = '')
$ErrorActionPreference = 'Stop'
if (!$Source) { $Source = Split-Path -Parent $PSScriptRoot }
$repo = [IO.Path]::GetFullPath($Source)
$python = 'C:\ApolloCI\python\Scripts\python.exe'
if (!(Test-Path -LiteralPath $python -PathType Leaf)) { throw 'Install the Apollo CI tools on this PC first.' }
& $python -I -c 'import sys, yaml; assert sys.version_info[:3] == (3,12,10); assert tuple(map(int,yaml.__version__.split(chr(46)))) == (6,0,3)' 2>$null
if ($LASTEXITCODE) {
    & $python -m pip install --only-binary=:all: PyYAML==6.0.3
    if ($LASTEXITCODE) { throw 'Local verification parser installation failed.' }
}
$arguments = @((Join-Path $repo 'tools\local_verification.py'), '--source', $repo)
$arguments += @('--mode', $Mode.ToLowerInvariant(), '--scope', $Scope.ToLowerInvariant())
$arguments += @('--performance', $Performance.ToLowerInvariant())
foreach ($test in $PythonTest) { $arguments += @('--python-test', $test) }
if ($CTestRegex) { $arguments += @('--ctest-regex', $CTestRegex) }
if (!$NoBrowser) { $arguments += '--open' }
if ($Plan) { $arguments += '--plan' }
if ($CustomerModels) { $arguments += @('--customer-models', $CustomerModels) }
& $python @arguments
exit $LASTEXITCODE
