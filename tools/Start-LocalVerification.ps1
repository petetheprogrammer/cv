[CmdletBinding()]
param([string]$Source = (Split-Path -Parent $PSScriptRoot), [switch]$NoBrowser, [switch]$Plan)
$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath($Source)
$python = 'C:\ApolloCI\python\Scripts\python.exe'
if (!(Test-Path -LiteralPath $python -PathType Leaf)) { throw 'Install the Apollo CI tools on this PC first.' }
& $python -I -c 'import sys; assert sys.version_info[:3] == (3,12,10); import yaml; assert yaml.__version__ == "6.0.3"' 2>$null
if ($LASTEXITCODE) {
    & $python -m pip install --only-binary=:all: PyYAML==6.0.3
    if ($LASTEXITCODE) { throw 'Local verification parser installation failed.' }
}
$arguments = @((Join-Path $repo 'tools\local_verification.py'), '--source', $repo)
if (!$NoBrowser) { $arguments += '--open' }
if ($Plan) { $arguments += '--plan' }
& $python @arguments
exit $LASTEXITCODE
