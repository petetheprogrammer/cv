param([string]$DependencyRoot = (Join-Path (Split-Path -Parent $PSScriptRoot) '.deps'))
$ErrorActionPreference = 'Stop'
$DependencyRoot = [IO.Path]::GetFullPath($DependencyRoot)
$hostRoot = Join-Path $DependencyRoot 'GtunerIV'
$pythonRoot = Join-Path $DependencyRoot 'GtunerPython38'
$hostExecutable = Join-Path $hostRoot 'Gtuner.exe'
$pythonExecutable = Join-Path $pythonRoot 'python.exe'
$verification = 'import ctypes,cv2,numpy; assert cv2.__version__ == ''4.2.0''; assert numpy.__version__ == ''1.19.5''; print(''Gtuner Python dependencies verified'')'
if ((Test-Path -LiteralPath $hostExecutable) -and (Test-Path -LiteralPath $pythonExecutable)) {
    & $pythonExecutable -c $verification
    if ($LASTEXITCODE -ne 0) { throw 'Existing Gtuner dependencies need repair; existing files were preserved.' }
    Write-Output "Gtuner helper is already installed at $hostRoot"
    exit 0
}
if ((Test-Path -LiteralPath $hostRoot) -or (Test-Path -LiteralPath $pythonRoot)) {
    throw 'An incomplete helper directory already exists. Use a fresh -DependencyRoot to preserve it.'
}
[void][IO.Directory]::CreateDirectory($DependencyRoot)
$downloads = Join-Path $DependencyRoot 'gtuner-downloads'
[void][IO.Directory]::CreateDirectory($downloads)
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Fetch-Verified([string]$name,[string]$url,[string]$sha256,[string]$method='Get') {
    $destination=Join-Path $downloads $name
    if (!(Test-Path -LiteralPath $destination)) {
        Invoke-WebRequest -UseBasicParsing -Uri $url -Method $method -OutFile $destination
    }
    if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ine $sha256) {
        throw ('Download hash does not match the reviewed release: '+$name)
    }
    return $destination
}
$hostZip=Fetch-Verified 'GtunerIV.zip' 'https://isystem.com.br/GtunerIV/download.php?WIN' 'F0D54B6F38D896D4EC090C4C97AC66CC6BF3ABC8B038641954631AEFE52764A8' 'Post'
$pythonZip=Fetch-Verified 'python-3.8.10-embed-amd64.zip' 'https://www.python.org/ftp/python/3.8.10/python-3.8.10-embed-amd64.zip' 'ABBE314E9B41603DDE0A823B76F5BBBE17B3DE3E5AC4EF06B759DA5466711271'
$numpyWheel=Fetch-Verified 'numpy-1.19.5-cp38-cp38-win_amd64.whl' 'https://files.pythonhosted.org/packages/5a/13/25a83b9aae5fe9460b1997f5ba48814783d7f460bbbd8cadd96e1481ddf0/numpy-1.19.5-cp38-cp38-win_amd64.whl' '811DAEE36A58DC79CF3D8BDD4A490E4277D0E4B7D103A001A4E73DDB48E7E6AA'
$opencvWheel=Fetch-Verified 'opencv_python-4.2.0.34-cp38-cp38-win_amd64.whl' 'https://files.pythonhosted.org/packages/df/9e/56d8b98652ecac8c8f9e59b7f00d5d99a9fa86661adcf324b8dc73351a6b/opencv_python-4.2.0.34-cp38-cp38-win_amd64.whl' 'E2206BB8C17C0F212F1F356D82D72DD090FF4651994034416DA9BF0C29732825'
[IO.Compression.ZipFile]::ExtractToDirectory($hostZip,$hostRoot)
[IO.Compression.ZipFile]::ExtractToDirectory($pythonZip,$pythonRoot)
$pythonLib=Join-Path $pythonRoot 'Lib'
[IO.Compression.ZipFile]::ExtractToDirectory((Join-Path $pythonRoot 'python38.zip'),$pythonLib)
$sitePackages=Join-Path $pythonLib 'site-packages'
[void][IO.Directory]::CreateDirectory($sitePackages)
[IO.Compression.ZipFile]::ExtractToDirectory($numpyWheel,$sitePackages)
[IO.Compression.ZipFile]::ExtractToDirectory($opencvWheel,$sitePackages)
# Gpython embeds CPython using the standard Lib/DLLs layout, not python.exe's _pth layout.
$nativeModules=Join-Path $pythonRoot 'DLLs'
[void][IO.Directory]::CreateDirectory($nativeModules)
Get-ChildItem -LiteralPath $pythonRoot -File | Where-Object {
    $_.Extension -eq '.pyd' -or ($_.Extension -eq '.dll' -and $_.Name -notmatch '^python')
} | Copy-Item -Destination $nativeModules
[IO.File]::WriteAllText((Join-Path $pythonRoot 'python38._pth'),"python38.zip`n.`nLib/site-packages`nimport site`n",(New-Object Text.UTF8Encoding($false)))
& $pythonExecutable -c $verification
if ($LASTEXITCODE -ne 0) { throw 'The isolated Gtuner Python dependencies did not pass import verification.' }
Write-Output "Installed vendor helper: $hostExecutable"
Write-Output 'No system Python, PATH, firmware, device settings, memory slots, or controller output was changed.'
