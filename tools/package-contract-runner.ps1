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
$executables = @('licensing_tests.exe','model_delivery_tests.exe')
foreach ($name in $executables) {
    if (!(Test-Path -LiteralPath (Join-Path $build $name) -PathType Leaf)) { throw "Build the native contract test runner first: $name" }
}
if (Test-Path -LiteralPath $output) { throw 'Contract runner output already exists; select a fresh output directory.' }
$null = New-Item -ItemType Directory -Path $output
foreach ($name in $executables) { Copy-Item -LiteralPath (Join-Path $build $name) -Destination $output }
$priorPath = $env:PATH
try {
    $env:PATH = "$qt/Tools/mingw1310_64/bin;$qt/6.11.3/mingw_64/bin;$priorPath"
    foreach ($name in $executables) {
        & "$qt/6.11.3/mingw_64/bin/windeployqt.exe" --release --no-translations --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler --skip-plugin-types generic,networkinformation (Join-Path $output $name)
        if ($LASTEXITCODE -ne 0) { throw "Contract runner runtime deployment failed: $name" }
    }
} finally { $env:PATH = $priorPath }
Write-Output "Fresh desktop contract runners and their runtime: $output"
