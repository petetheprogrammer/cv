$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$priorPath = $env:PATH
try {
    $env:PATH = "$repoRoot/.deps/Qt/Tools/mingw1310_64/bin;$repoRoot/.deps/Qt/6.11.3/mingw_64/bin;$env:PATH"
    Start-Process -FilePath "$repoRoot/build/Apollo.exe" -WorkingDirectory "$repoRoot/build"
} finally { $env:PATH = $priorPath }
