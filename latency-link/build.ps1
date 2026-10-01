param([switch]$Test)
$ErrorActionPreference = 'Stop'
$output = Join-Path $PSScriptRoot 'dist'
New-Item -ItemType Directory -Path $output -Force | Out-Null
$compiler = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $compiler /nologo /target:winexe /platform:x64 /optimize+ "/win32manifest:$PSScriptRoot\app.manifest" "/out:$output\LinkPilot.exe" /reference:System.dll /reference:System.Core.dll /reference:System.Drawing.dll /reference:System.Windows.Forms.dll /reference:System.Web.Extensions.dll "$PSScriptRoot\Program.cs" "$PSScriptRoot\Metrics.cs"
if ($LASTEXITCODE -ne 0) { throw 'LinkPilot compilation failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'adapter-profile.ps1'),(Join-Path $PSScriptRoot 'README.md') -Destination $output -Force
if ($Test) {
    $testProcess = Start-Process -FilePath (Join-Path $output 'LinkPilot.exe') -ArgumentList '--self-test' -WindowStyle Hidden -PassThru -Wait
    Get-Content -LiteralPath (Join-Path $output 'self-test.txt')
    if ($testProcess.ExitCode -ne 0) { throw 'LinkPilot self-tests failed.' }
}
Write-Output (Join-Path $output 'LinkPilot.exe')
