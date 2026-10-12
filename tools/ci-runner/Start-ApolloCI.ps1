$ErrorActionPreference='Stop'
$ciRoot='C:\ApolloCI'
$settings=Get-Content -LiteralPath "$PSScriptRoot\runner-settings.json" -Raw | ConvertFrom-Json
if ($settings.schema -ne 1 -or [Security.Principal.WindowsIdentity]::GetCurrent().User.Value -cne $settings.ownerSid) { throw 'Open Apollo CI from the Windows account selected during setup.' }
$principal=[Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run CI as a standard user, never as administrator.' }
if ((Get-Process -Id $PID).SessionId -eq 0) { throw 'Native UI tests require your interactive desktop.' }
$env:APOLLO_CI_HOME=$ciRoot
$env:DOTNET_INSTALL_DIR="$ciRoot\dotnet"
$env:AGENT_TOOLSDIRECTORY="$ciRoot\toolcache"
$env:PATH="$ciRoot\pwsh;$ciRoot\python;$ciRoot\python\Scripts;C:\Program Files\Git\cmd;$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"
foreach ($name in @('PYTHONHOME','PYTHONPATH','QT_PLUGIN_PATH','QML2_IMPORT_PATH','GITHUB_TOKEN','GH_TOKEN')) {
    [Environment]::SetEnvironmentVariable($name,$null,'Process')
}
if (!(Test-Path -LiteralPath "$ciRoot\python\Scripts\python.exe")) {
    & $settings.pythonBase -I -c "import sys; assert sys.version_info[:3] == (3,12,10) and sys.maxsize > 2**32"
    if ($LASTEXITCODE) { throw 'Pinned Python 3.12.10 x64 is required.' }
    & $settings.pythonBase -I -m venv --copies "$ciRoot\python"
    if ($LASTEXITCODE) { throw 'Isolated CI Python environment could not be created.' }
}
& "$ciRoot\python\Scripts\python.exe" -I -c "import sys; assert sys.version_info[:3] == (3,12,10) and sys.maxsize > 2**32"
if ($LASTEXITCODE) { throw 'Pinned Python is unavailable.' }
Set-Location "$ciRoot\runner"
if (!(Test-Path -LiteralPath '.runner')) {
    Add-Type -AssemblyName System.Security
    $path="$ciRoot\registration\registration.dpapi"
    if (!(Test-Path -LiteralPath $path)) { throw 'PROX must prepare a fresh one-hour GitHub registration ticket.' }
    $bytes=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($path),$null,[Security.Cryptography.DataProtectionScope]::LocalMachine)
    try {
        $ticket=[Text.Encoding]::UTF8.GetString($bytes) | ConvertFrom-Json
        if ([DateTimeOffset]::Parse($ticket.expires_at) -le [DateTimeOffset]::UtcNow.AddMinutes(2)) { throw 'Registration ticket expired; request a fresh ticket from PROX.' }
        $env:ACTIONS_RUNNER_INPUT_TOKEN=$ticket.token
        & .\bin\Runner.Listener.exe configure --unattended --url https://github.com/petetheprogrammer/cv --name apollo-prox-windows --no-default-labels --labels apollo-prox-windows --work _work
        if ($LASTEXITCODE) { throw 'Runner registration failed; inspect before retrying.' }
    } finally {
        $env:ACTIONS_RUNNER_INPUT_TOKEN=$null; $ticket=$null
        [Array]::Clear($bytes,0,$bytes.Length)
    }
}
Write-Host 'Apollo CI is ready in your current account. Test windows may appear; keep the desktop unlocked. Ctrl+C stops the runner.'
& .\run.cmd
if ($LASTEXITCODE) { throw "Runner stopped with exit code $LASTEXITCODE." }
