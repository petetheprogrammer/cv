[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [Parameter(Mandatory=$true)][string]$PostgresRoot,
    [string]$Repository='petetheprogrammer/cv',
    [switch]$StartPaused
)
. "$PSScriptRoot/Host.Common.ps1"
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run this one-time service-task installation in administrator PowerShell.' }
if ($Repository -cnotmatch '^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$') { throw 'Invalid repository.' }
$Root = Assert-LocalDeploymentPath $Root
$PostgresRoot = Assert-LocalDeploymentPath $PostgresRoot
$agentHome = Join-Path $Root 'deployment-agent'
if ((Test-Path -LiteralPath $agentHome) -or (Get-ScheduledTask -TaskName ApolloBackendDeployment -ErrorAction SilentlyContinue)) { throw 'An agent already exists; preserve its state and inspect before replacing it.' }
$settings = [pscustomobject]@{schema=1;root=$Root;postgresRoot=$PostgresRoot;repository=$Repository;owner=$Repository.Split('/')[0];acceptAfter=[DateTimeOffset]::UtcNow.ToString('o')}
$null = Get-BackendHostContext $settings
if (!(Test-BackendHealth $Root)) { throw 'Existing backend must be healthy.' }
$null = Test-PublicLicensingOrigin (Join-Path $Root 'https-public.pem')
Write-Output 'Enter a fine-grained GitHub token for this repository with only Actions: read and Contents: read. It stays on this host.'
$secureToken = Read-Host 'GitHub read-only token' -AsSecureString
$pointer = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($secureToken)
$plainBytes = $null; $token = $null
try {
    $token = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($pointer)
    $repo = Invoke-DeploymentApi $Repository '' $token
    if ($repo.full_name -ine $Repository -or $repo.owner.login -ine $settings.owner) { throw 'Unexpected repository identity.' }
    $null = Invoke-DeploymentApi $Repository 'actions/workflows/backend-deployment.yml' $token
    $null = New-Item -ItemType Directory -Path $agentHome
    Protect-DeploymentDirectory $agentHome
    $null = New-Item -ItemType Directory -Path (Join-Path $agentHome 'inbox')
    $installedScripts = Join-Path $agentHome 'deployment'
    $null = New-Item -ItemType Directory -Path $installedScripts
    foreach ($name in @('Deployment.Common.ps1','Host.Common.ps1','Invoke-BackendAgent.ps1')) { Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $installedScripts }
    foreach ($name in @('Test-PublicHostingPreflight.ps1','PublicHostingTransition.Common.ps1')) { Copy-Item -LiteralPath (Join-Path $PSScriptRoot "../$name") -Destination $agentHome }
    Add-Type -AssemblyName System.Security
    $plainBytes = [Text.Encoding]::UTF8.GetBytes($token)
    $encrypted = [Security.Cryptography.ProtectedData]::Protect($plainBytes, $null, [Security.Cryptography.DataProtectionScope]::LocalMachine)
    [IO.File]::WriteAllBytes((Join-Path $agentHome 'github-token.dpapi'), $encrypted)
    Write-DeploymentJson (Join-Path $agentHome 'settings.json') $settings
    Write-DeploymentJson (Join-Path $agentHome 'state.json') @{schema=1;paused=[bool]$StartPaused;lastRun=0;pending=$null;installed=$null;lastPoll=$null;lastFailure=$null;lastStatus='Installed; waiting for a new owner-approved request.'}
} finally {
    [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($pointer)
    if ($null -ne $plainBytes) { [Array]::Clear($plainBytes,0,$plainBytes.Length) }
    $token=$null; $secureToken=$null
}
if ($agentHome.Contains('"')) { throw 'Invalid task path.' }
$arguments = '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "' + (Join-Path $agentHome 'deployment/Invoke-BackendAgent.ps1') + '" -AgentHome "' + $agentHome + '"'
$action = New-ScheduledTaskAction -Execute "$env:SystemRoot/System32/WindowsPowerShell/v1.0/powershell.exe" -Argument $arguments
$trigger = New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes(1) -RepetitionInterval (New-TimeSpan -Minutes 1)
$taskSettings = New-ScheduledTaskSettingsSet -MultipleInstances IgnoreNew -ExecutionTimeLimit (New-TimeSpan -Minutes 15) -StartWhenAvailable -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
$taskPrincipal = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
$null = Register-ScheduledTask -TaskName ApolloBackendDeployment -Action $action -Trigger $trigger -Settings $taskSettings -Principal $taskPrincipal -Description 'Pulls owner-approved, checked backend packages; respects scheduling, preserves configuration, and recovers failed application switches. No builds or CI runner.'
Write-Output 'Installed ApolloBackendDeployment (one-minute poll). No backend restart or deployment was performed. Approve a NEW request in GitHub after this setup.'
