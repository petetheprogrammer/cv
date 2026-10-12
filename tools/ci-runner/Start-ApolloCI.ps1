$ErrorActionPreference='Stop'
$ciRoot='C:\ApolloCI'
if ($env:USERNAME -ine 'ApolloCI') { throw 'Sign in to the dedicated ApolloCI Windows account first.' }
$principal=[Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run CI as a standard user, never as administrator.' }
$env:APOLLO_CI_HOME=$ciRoot
$env:DOTNET_INSTALL_DIR="$ciRoot\dotnet"
$env:AGENT_TOOLSDIRECTORY="$ciRoot\toolcache"
$env:PATH="$ciRoot\pwsh;$ciRoot\python;$ciRoot\python\Scripts;C:\Program Files\Git\cmd;$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"
foreach ($name in @('PYTHONHOME','PYTHONPATH','QT_PLUGIN_PATH','QML2_IMPORT_PATH','GITHUB_TOKEN','GH_TOKEN')) {
    [Environment]::SetEnvironmentVariable($name,$null,'Process')
}
if (!(Test-Path -LiteralPath "$ciRoot\python\python.exe")) {
    $installer="$ciRoot\downloads\python-3.12.10-amd64.exe"
    $signature=Get-AuthenticodeSignature -LiteralPath $installer
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch '(?:^|, )O=Python Software Foundation(?:,|$)') { throw 'Python installer signature is not valid.' }
    $install=Start-Process -FilePath $installer -ArgumentList @('/quiet','InstallAllUsers=0',"TargetDir=$ciRoot\python",'Include_launcher=0','InstallLauncherAllUsers=0','PrependPath=0','AssociateFiles=0','Include_test=0','Include_doc=0','Include_dev=1','Include_pip=1','Shortcuts=0') -PassThru -Wait -WindowStyle Hidden
    if ($install.ExitCode -ne 0) { throw "Python setup failed ($($install.ExitCode))." }
}
& "$ciRoot\python\python.exe" -I -c "import sys; assert sys.version_info[:3] == (3,12,10) and sys.maxsize > 2**32"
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
Write-Host 'Apollo CI is ready. Keep this account signed in and unlocked during native UI tests. Ctrl+C stops the runner.'
& .\run.cmd
if ($LASTEXITCODE) { throw "Runner stopped with exit code $LASTEXITCODE." }
