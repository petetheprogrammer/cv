$ErrorActionPreference='Stop'
$ciRoot='C:\ApolloCI'
$workspace="$ciRoot\runner\_work\cv\cv"
if ($env:APOLLO_CI_HOME -cne $ciRoot -or
    $env:RUNNER_ENVIRONMENT -ne 'self-hosted' -or $env:GITHUB_REPOSITORY -cne 'petetheprogrammer/cv' -or
    $env:GITHUB_ACTOR -cne 'petetheprogrammer' -or $env:GITHUB_TRIGGERING_ACTOR -cne 'petetheprogrammer' -or
    $env:GITHUB_WORKSPACE -ine $workspace) { throw 'Unexpected local runner identity or workspace.' }
$settings=Get-Content -LiteralPath "$PSScriptRoot\runner-settings.json" -Raw | ConvertFrom-Json
if ($settings.schema -ne 1 -or [Security.Principal.WindowsIdentity]::GetCurrent().User.Value -cne $settings.ownerSid) { throw 'Unexpected local runner Windows identity.' }
$principal=[Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'CI must run without administrator privileges.' }
if ((Get-Process -Id $PID).SessionId -eq 0) { throw 'Native UI tests require your interactive session, not a Windows service.' }
$event=Get-Content -LiteralPath $env:GITHUB_EVENT_PATH -Raw | ConvertFrom-Json
if ($event.repository.private -ne $true -or $event.repository.full_name -cne 'petetheprogrammer/cv') { throw 'Only the private Apollo repository may use this runner.' }
if ($env:GITHUB_EVENT_NAME -eq 'pull_request') {
    if ($event.pull_request.head.repo.full_name -cne 'petetheprogrammer/cv' -or
        $event.pull_request.user.login -cne 'petetheprogrammer') { throw 'External pull requests may not run on PROX.' }
} elseif ($env:GITHUB_EVENT_NAME -eq 'push') {
    if ($env:GITHUB_REF -cne 'refs/heads/main') { throw 'Only main push verification may use PROX.' }
} elseif ($env:GITHUB_EVENT_NAME -ne 'workflow_dispatch') { throw 'Unsupported local runner event.' }

# Check every ancestor before checkout can clean an old job. No development
# worktree, mounted directory, cache junction or owner profile is a valid target.
for ($item=[IO.DirectoryInfo]$workspace; $null -ne $item; $item=$item.Parent) {
    if ($item.Exists -and ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Runner workspace ancestors may not be links.' }
}
if (Test-Path -LiteralPath $workspace) {
    $pending=[Collections.Generic.Queue[string]]::new(); $pending.Enqueue($workspace)
    while ($pending.Count) {
        foreach ($item in Get-ChildItem -LiteralPath $pending.Dequeue() -Force) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                $allowed=@("$workspace\.deps\ApolloTraining","$workspace\.deps\ApolloAnnotation")
                if ($item.FullName -notin $allowed -or $item.LinkType -ne 'Junction' -or
                    @($item.Target).Count -ne 1 -or [IO.Path]::GetFullPath($item.Target[0]) -ine "$workspace\.deps\ApolloPython") {
                    throw 'Unexpected link in previous CI checkout; inspect it before cleanup.'
                }
                # Delete only this validated link, without recursion/following it.
                [IO.Directory]::Delete($item.FullName, $false)
            } elseif ($item.PSIsContainer) { $pending.Enqueue($item.FullName) }
        }
    }
}
& "$ciRoot\python\Scripts\python.exe" -I -c "import sys; assert sys.version_info[:3] == (3,12,10) and sys.maxsize > 2**32"
if ($LASTEXITCODE) { throw 'Pinned local Python installation is unavailable.' }
if (!(Test-Path -LiteralPath "$ciRoot\pwsh\pwsh.exe")) { throw 'Local PowerShell 7 is unavailable.' }
Write-Output 'Non-elevated runner and separate checkout verified; full verification remains required.'
