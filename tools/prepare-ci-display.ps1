param([switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
if (!$CheckOnly -and ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted')) {
    throw 'Display changes are restricted to disposable GitHub-hosted runners.'
}
$repo = Split-Path -Parent $PSScriptRoot
$compiler = Join-Path $repo '.deps/Qt/Tools/mingw1310_64/bin/g++.exe'
$env:PATH = "$(Split-Path -Parent $compiler);$env:PATH"
$program = Join-Path $repo '.tools/ci-display.exe'
& $compiler -std=c++20 -O2 -static -o $program (Join-Path $PSScriptRoot 'prepare-ci-display.cpp') -luser32
if ($LASTEXITCODE -ne 0) { throw 'CI display helper build failed.' }
if ($CheckOnly) { & $program --check } else { & $program }
if ($LASTEXITCODE -ne 0) { throw 'Native CI display prerequisite failed; no UI checks may be skipped.' }
