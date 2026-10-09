$ErrorActionPreference = 'Stop'
$checks = 0
foreach ($file in Get-ChildItem -LiteralPath $PSScriptRoot -Filter '*.ps1') {
    $tokens = $null; $errors = $null
    [void][Management.Automation.Language.Parser]::ParseFile($file.FullName, [ref]$tokens, [ref]$errors)
    if ($errors.Count) { throw "PowerShell parse failure: $($file.Name)" }
    $checks++
}
$config = & "$PSScriptRoot/New-TunnelConfig.ps1" -TunnelId '00000000-0000-0000-0000-000000000001' -CredentialPath 'C:\fixture\credentials.json'
if (($config -split '\n' | Where-Object { $_ -match '^  - service:' }).Count -ne 1 -or
    $config -notmatch 'service: http_status:404' -or $config -match 'hostname:|https?://|tcp://|warp-routing|token:|origincert:') { throw 'Ingress must be catch-all 404 only.' }
$checks++
if ($config -notmatch 'metrics: 127\.0\.0\.1:20241') { throw 'Metrics must remain loopback-only.' }
$checks++
foreach ($bad in @('relative.json', 'C:relative.json', '\root-relative.json', '\\server\share\key.json',
                  "C:\bad`nservice: http://localhost", "C:\bad'file.json", "C:\bad`tfile.json")) {
    $rejected = $false
    try { & "$PSScriptRoot/New-TunnelConfig.ps1" -TunnelId '00000000-0000-0000-0000-000000000001' -CredentialPath $bad | Out-Null } catch { $rejected = $true }
    if (!$rejected) { throw 'Unsafe credential path accepted.' }
    $checks++
}
$binary = & "$PSScriptRoot/Get-Cloudflared.ps1"
$temporary = Join-Path ([IO.Path]::GetTempPath()) ('sleetvision-ingress-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temporary | Out-Null
$hidden = New-Item -ItemType Directory -Path (Join-Path $temporary 'hidden-parent')
$hidden.Attributes = $hidden.Attributes -bor [IO.FileAttributes]::Hidden
& "$PSScriptRoot/Assert-TunnelDestination.ps1" -Path (Join-Path $hidden.FullName 'new-state')
$checks++
& "$PSScriptRoot/Assert-TunnelDestination.ps1" -Path (Join-Path $env:ProgramData ('sleetvision-fixture-' + [guid]::NewGuid().ToString('N')))
$checks++
$junction = Join-Path $temporary 'redirected-parent'
New-Item -ItemType Junction -Path $junction -Target $hidden.FullName | Out-Null
foreach ($bad in @($temporary, (Join-Path $junction 'new-state'))) {
    $rejected = $false
    try { & "$PSScriptRoot/Assert-TunnelDestination.ps1" -Path $bad } catch { $rejected = $true }
    if (!$rejected) { throw 'Existing/redirected destination accepted.' }
    $checks++
}
$path = Join-Path $temporary 'config.yml'
[IO.File]::WriteAllText($path, $config, (New-Object Text.UTF8Encoding($false)))
& $binary --config $path tunnel ingress validate
if ($LASTEXITCODE) { throw 'Official cloudflared rejected ingress fixture.' }
$checks++
$match = & $binary --config $path tunnel ingress rule https://staging.sleetvision.com/owner 2>&1
if ($LASTEXITCODE -or ($match -join "`n") -notmatch 'service: http_status:404') { throw 'Catch-all rule fixture did not match 404.' }
$checks++
$getter = Get-Content -Raw -LiteralPath "$PSScriptRoot/Get-Cloudflared.ps1"
$installer = Get-Content -Raw -LiteralPath "$PSScriptRoot/Install-TunnelService.ps1"
$getPin = [regex]::Match($getter, "expected = '([a-f0-9]{64})'").Groups[1].Value
$installPin = [regex]::Match($installer, "expected = '([a-f0-9]{64})'").Groups[1].Value
if (!$getPin -or $getPin -ne $installPin) { throw 'Download/install binary checksum pins differ.' }
$checks++
Write-Output "PASS: $checks tunnel-only checks; no service installation, backend, desktop, GPU, Titan or credentials used."
