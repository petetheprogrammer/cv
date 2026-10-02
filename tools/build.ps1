param([switch]$Deploy)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$priorPath = $env:PATH
Push-Location $repoRoot
try {
    $env:PATH = "$repoRoot/.deps/Qt/Tools/mingw1310_64/bin;$repoRoot/.deps/Qt/6.10.3/mingw_64/bin;$env:PATH"
    $env:YOLO_CONFIG_DIR = "$repoRoot/artifacts/test-settings"
    $env:YOLO_OFFLINE = 'true'
    $env:YOLO_AUTOINSTALL = 'false'
    New-Item -ItemType Directory -Path $env:YOLO_CONFIG_DIR -Force | Out-Null
    cmake --preset windows-local
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
    cmake --build --preset windows-local --parallel 6
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    ctest --preset windows-local --output-junit test-results.xml
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
    if ($Deploy) {
        cmake --install build --prefix dist/Apollo
        if ($LASTEXITCODE -ne 0) { throw 'Local installation failed.' }
        & ./tools/sync-plugins.ps1 -Destination dist/Apollo/plugins
        & ./.deps/Qt/6.10.3/mingw_64/bin/windeployqt.exe --release --no-translations --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler --skip-plugin-types generic,networkinformation dist/Apollo/Apollo.exe
        if ($LASTEXITCODE -ne 0) { throw 'Qt deployment failed.' }
        Copy-Item -LiteralPath README.md,SECURITY.md,THIRD_PARTY_NOTICES.md -Destination dist/Apollo
        Copy-Item -LiteralPath '.deps/Qt/6.10.3/mingw_64/sbom' -Destination dist/Apollo -Recurse -Force
        Copy-Item -LiteralPath '.deps/Qt/Tools/mingw1310_64/licenses' -Destination dist/Apollo -Recurse -Force
        Write-Output 'Local runnable bundle: dist/Apollo/Apollo.exe'
    }
} finally { $env:PATH = $priorPath; Pop-Location }
