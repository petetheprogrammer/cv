param(
    [switch]$Deploy,
    [switch]$BetaRelease,
    [string]$ProtectedPythonBuilder='',
    [string]$RuntimeCache='',
    [ValidateSet('All','Build','Test','Bundle')][string]$Stage = 'All',
    [ValidateRange(1,16)][int]$MaxBuildJobs = 2,
    [ValidateRange(1,16)][int]$MaxTestJobs = 2,
    [string]$CTestRegex = ''
)
$ErrorActionPreference = 'Stop'
if ($Deploy -and $Stage -ne 'All') { throw 'Use -Deploy with the default All stage, or use -Stage Bundle after successful tests.' }
$repoRoot = Split-Path -Parent $PSScriptRoot
$priorPath = $env:PATH
Push-Location $repoRoot
try {
    $env:PATH = "$repoRoot/.deps/Qt/Tools/mingw1310_64/bin;$repoRoot/.deps/Qt/6.11.3/mingw_64/bin;$env:PATH"
    $env:YOLO_CONFIG_DIR = "$repoRoot/artifacts/test-settings"
    $env:YOLO_OFFLINE = 'true'
    $env:YOLO_AUTOINSTALL = 'false'
    New-Item -ItemType Directory -Path $env:YOLO_CONFIG_DIR -Force | Out-Null
    if ($Stage -in @('All','Build')) {
        # Explicitly clear a previous launcher when caching is not requested.
        if ($BetaRelease) { & ./tools/Configure-BetaRelease.ps1 }
        else { cmake --preset windows-local "-DCMAKE_CXX_COMPILER_LAUNCHER:STRING=$env:CMAKE_CXX_COMPILER_LAUNCHER" }
        if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
        cmake --build --preset windows-local --parallel $MaxBuildJobs
        if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    }
    if ($Stage -in @('All','Test')) {
        $selection = @()
        if ($CTestRegex) { $selection = @('-R', $CTestRegex) }
        ctest --preset windows-local --parallel $MaxTestJobs --no-tests=error --output-junit test-results.xml @selection
        if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
    }
    # In CI the preceding Build and Test steps must succeed before Bundle runs.
    if ($Deploy -or $Stage -eq 'Bundle') {
        # Install into a clean generated bundle. Old artifacts remain recoverable;
        # a stale owner prototype/helper must never survive a new customer install.
        $bundlePath = [IO.Path]::GetFullPath((Join-Path $repoRoot 'dist/Apollo'))
        $archiveRoot = [IO.Path]::GetFullPath((Join-Path $repoRoot 'artifacts/previous-bundles'))
        $archivePath = [IO.Path]::GetFullPath((Join-Path $archiveRoot ('Apollo-' + [guid]::NewGuid().ToString('N'))))
        if ($bundlePath -ne [IO.Path]::GetFullPath("$repoRoot/dist/Apollo") -or !$archivePath.StartsWith($archiveRoot + [IO.Path]::DirectorySeparatorChar)) { throw 'Unsafe generated bundle destination.' }
        if (Test-Path -LiteralPath $bundlePath) {
            New-Item -ItemType Directory -Path $archiveRoot -Force | Out-Null
            Move-Item -LiteralPath $bundlePath -Destination $archivePath
            Write-Output "Previous generated bundle preserved at $archivePath"
        }
        cmake --install build --prefix dist/Apollo
        if ($LASTEXITCODE -ne 0) { throw 'Local installation failed.' }
        $builder=if($ProtectedPythonBuilder){$ProtectedPythonBuilder}else{"$repoRoot/.tools/protected-build/Scripts/python.exe"}
        $componentTime = [Diagnostics.Stopwatch]::StartNew()
        & ./tools/Prepare-CustomerRuntime.ps1 -Destination "$bundlePath/python-runtime" -Python $builder -Cache $RuntimeCache
        Write-Output ('Bundle runtime assembly: {0:N1}s' -f $componentTime.Elapsed.TotalSeconds)
        $componentTime.Restart()
        & ./tools/Finalize-CustomerPython.ps1 -BundleRoot $bundlePath -MaxBuildJobs $MaxBuildJobs -BuilderPython $builder
        Write-Output ('Bundle embedded modules and checks: {0:N1}s' -f $componentTime.Elapsed.TotalSeconds)
        $updateConfig = Get-Content -LiteralPath "$bundlePath/update-config.json" -Raw | ConvertFrom-Json
        if ($updateConfig.channel -ceq 'beta') {
            & ./tools/Install-BetaNativePackages.ps1 -BundleRoot $bundlePath
        }
        & ./tools/sync-plugins.ps1 -Destination dist/Apollo/plugins
        & ./.deps/Qt/6.11.3/mingw_64/bin/windeployqt.exe --release --no-translations --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler --skip-plugin-types generic,networkinformation dist/Apollo/Apollo.exe
        if ($LASTEXITCODE -ne 0) { throw 'Qt deployment failed.' }
        Copy-Item -LiteralPath README.md,SECURITY.md,THIRD_PARTY_NOTICES.md -Destination dist/Apollo
        Copy-Item -LiteralPath '.deps/Qt/6.11.3/mingw_64/sbom' -Destination dist/Apollo -Recurse -Force
        Copy-Item -LiteralPath '.deps/Qt/Tools/mingw1310_64/licenses' -Destination dist/Apollo -Recurse -Force
        & ./tools/Assert-ControllerDistribution.ps1 -BundleRoot dist/Apollo
        & ./tools/Assert-InternalToolsDistribution.ps1 -BundleRoot dist/Apollo
        Write-Output 'Local runnable bundle: dist/Apollo/Apollo.exe'
    }
} finally { $env:PATH = $priorPath; Pop-Location }
