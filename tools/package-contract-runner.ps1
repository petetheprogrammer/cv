[CmdletBinding()]
param([string]$BuildRoot = 'build', [string]$OutputDirectory = 'artifacts/contract-runner', [string]$QtRoot = '.deps/Qt')
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
function RepoPath([string]$Path) {
    if ([IO.Path]::IsPathRooted($Path)) { return [IO.Path]::GetFullPath($Path) }
    return [IO.Path]::GetFullPath((Join-Path $repo $Path))
}
$build = RepoPath $BuildRoot
$output = RepoPath $OutputDirectory
$qt = RepoPath $QtRoot
$executable = Join-Path $build 'licensing_tests.exe'
if (!(Test-Path -LiteralPath $executable -PathType Leaf)) { throw 'Build the native licensing test runner first.' }
if (Test-Path -LiteralPath $output) { throw 'Contract runner output already exists; select a fresh output directory.' }
$null = New-Item -ItemType Directory -Path $output
Copy-Item -LiteralPath $executable -Destination $output
$priorPath = $env:PATH
try {
    $env:PATH = "$qt/Tools/mingw1310_64/bin;$qt/6.10.3/mingw_64/bin;$priorPath"
    & "$qt/6.10.3/mingw_64/bin/windeployqt.exe" --release --no-translations --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler --skip-plugin-types generic,networkinformation "$output/licensing_tests.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Contract runner runtime deployment failed.' }
} finally { $env:PATH = $priorPath }
Write-Output "Fresh desktop contract runner and its runtime: $output"
