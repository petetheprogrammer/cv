param([switch]$PreparedBootstrap, [switch]$PackTool)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $repoRoot
try {
    if (!(Get-Command cmake -ErrorAction SilentlyContinue) -or !(Get-Command ninja -ErrorAction SilentlyContinue)) {
        throw 'Install CMake 3.24+ and Ninja from their official Windows distributions, add to PATH, then retry.'
    }
    if (!(Test-Path '.tools/bootstrap/Scripts/python.exe')) {
        if ($PreparedBootstrap) { throw 'Verified bootstrap environment is missing.' }
        python -m venv .tools/bootstrap
        if ($LASTEXITCODE -ne 0) { throw 'Python 3.11+ is required to bootstrap the build.' }
    }
    if (!$PreparedBootstrap) {
        & ./.tools/bootstrap/Scripts/python.exe -m pip install -r tools/bootstrap-requirements.txt
        if ($LASTEXITCODE -ne 0) { throw 'Build-tool installation failed.' }
    } else {
        # Local verification supplies this only after checking every byte of
        # the installed, dependency-keyed environment. No pip/index roundtrip.
        Write-Output 'Using the verified installed bootstrap environment.'
    }
    if (!(Test-Path '.deps/Qt/6.11.3/mingw_64/lib/cmake/Qt6/Qt6Config.cmake') -or
        !(Test-Path '.deps/Qt/6.11.3/mingw_64/lib/cmake/Qt6NetworkAuth/Qt6NetworkAuthConfig.cmake')) {
        & ./.tools/bootstrap/Scripts/python.exe tools/install-qt.py
        if ($LASTEXITCODE -ne 0) { throw 'Verified Qt kit installation failed.' }
    }
    if (!(Test-Path '.deps/Qt/Tools/mingw1310_64/bin/g++.exe')) {
        & ./.tools/bootstrap/Scripts/python.exe -m aqt install-tool windows desktop tools_mingw1310 qt.tools.win64_mingw1310 -O .deps/Qt
        if ($LASTEXITCODE -ne 0) { throw 'Compiler archive installation failed.' }
    }
    & "$PSScriptRoot/prepare-updater.ps1" -PackTool:$PackTool
    Write-Output 'Project-local Qt 6.11.3, MinGW 13.1 and the pinned updater are ready. Run ./tools/build.ps1.'
} finally { Pop-Location }
