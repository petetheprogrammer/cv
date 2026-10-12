# Shared by hosted CI and the installed host agent. No service actions at import.
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Write-DeploymentJson([string]$Path, $Value) {
    $temporary = $Path + '.' + [guid]::NewGuid().ToString('N') + '.tmp'
    [IO.File]::WriteAllText($temporary, ($Value | ConvertTo-Json -Depth 32))
    if (Test-Path -LiteralPath $Path) { [IO.File]::Replace($temporary, $Path, [NullString]::Value) }
    else { [IO.File]::Move($temporary, $Path) }
}

function Assert-LocalDeploymentPath([string]$Path, [string]$Within = '') {
    if (![IO.Path]::IsPathRooted($Path) -or $Path.StartsWith('\\')) { throw 'An absolute local path is required.' }
    if ($env:OS -eq 'Windows_NT' -and $Path -notmatch '^[A-Za-z]:[\\/]') { throw 'A fully qualified drive path is required.' }
    $full = [IO.Path]::GetFullPath($Path).TrimEnd('\')
    if ($Within) {
        # Both sides must use canonical Windows separators before containment.
        $withinRoot = Assert-LocalDeploymentPath $Within
        if (!$full.StartsWith($withinRoot + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Path escaped the deployment root.' }
    }
    for ($part = $full; $part; $part = Split-Path -Parent $part) {
        if ((Test-Path -LiteralPath $part) -and ((Get-Item -LiteralPath $part -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Redirected deployment paths are forbidden.' }
    }
    return $full
}

function Protect-DeploymentDirectory([string]$Path) {
    $null = Assert-LocalDeploymentPath $Path
    $acl = [Security.AccessControl.DirectorySecurity]::new()
    $acl.SetAccessRuleProtection($true, $false)
    foreach ($sid in @('S-1-5-18', 'S-1-5-32-544')) {
        $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.SecurityIdentifier]::new($sid), 'FullControl', 'ContainerInherit,ObjectInherit', 'None', 'Allow'))
    }
    Set-Acl -LiteralPath $Path -AclObject $acl
}

function Get-DeploymentInstant([string]$Text) {
    if ($Text -cnotmatch '^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(Z|[+-]\d{2}:\d{2})$') { throw 'Use an ISO timestamp with seconds and Z or an explicit offset.' }
    return [DateTimeOffset]::Parse($Text, [Globalization.CultureInfo]::InvariantCulture)
}

function Assert-DeploymentRequest($Request) {
    if ($Request.schema -ne 1 -or $Request.action -cnotin @('deploy', 'pause', 'resume', 'cancel')) { throw 'Unknown deployment request.' }
    if ([string]$Request.approvalRun -notmatch '^[1-9][0-9]*$') { throw 'Invalid approval run.' }
    if ($Request.action -ne 'deploy') { return }
    if ($Request.commit -cnotmatch '^[a-f0-9]{40}$' -or [string]$Request.verificationRun -notmatch '^[1-9][0-9]*$') { throw 'Invalid source provenance.' }
    if ($Request.timing -cnotin @('window', 'at', 'now')) { throw 'Unknown deployment timing.' }
    $null = [TimeZoneInfo]::FindSystemTimeZoneById($Request.timeZone)
    foreach ($time in @($Request.windowStart, $Request.windowEnd)) {
        if ($time -cnotmatch '^([01][0-9]|2[0-3]):[0-5][0-9]$') { throw 'Window times must be HH:mm.' }
    }
    if ($Request.windowStart -eq $Request.windowEnd) { throw 'The maintenance window must have a start and end.' }
    $days = @($Request.days)
    if (!$days.Count -or @($days | Where-Object { $_ -cnotin @('Sunday','Monday','Tuesday','Wednesday','Thursday','Friday','Saturday') }).Count -or @($days | Select-Object -Unique).Count -ne $days.Count) { throw 'Invalid maintenance days.' }
    if ($Request.timing -eq 'at') { $null = Get-DeploymentInstant $Request.notBefore }
    elseif ($Request.notBefore) { throw 'notBefore is only used with at-time deployment.' }
}

function Test-DeploymentDue($Request, [bool]$Paused, [DateTimeOffset]$Now = [DateTimeOffset]::UtcNow) {
    Assert-DeploymentRequest $Request
    if ($Paused -or $Request.action -ne 'deploy') { return $false }
    if ($Request.timing -eq 'now') { return $true }
    if ($Request.timing -eq 'at') {
        $start = Get-DeploymentInstant $Request.notBefore
        return ($Now -ge $start -and $Now -lt $start.AddHours(1))
    }
    $local = [TimeZoneInfo]::ConvertTime($Now, [TimeZoneInfo]::FindSystemTimeZoneById($Request.timeZone))
    $clock = $local.ToString('HH:mm', [Globalization.CultureInfo]::InvariantCulture)
    $day = $local.DayOfWeek.ToString()
    if ($Request.windowStart -lt $Request.windowEnd) {
        return ($day -cin $Request.days -and $clock -ge $Request.windowStart -and $clock -lt $Request.windowEnd)
    }
    # For an overnight window, the selected day is the day the window opens.
    if ($clock -ge $Request.windowStart) { return $day -cin $Request.days }
    return ($clock -lt $Request.windowEnd -and $local.AddDays(-1).DayOfWeek.ToString() -cin $Request.days)
}

function Update-DeploymentState($State, $Request, [string]$Directory) {
    Assert-DeploymentRequest $Request
    switch ($Request.action) {
        deploy {
            $State.pending = [pscustomobject]@{request=$Request;directory=$Directory}
            $State.lastStatus = 'Approved update queued; waiting for schedule or resume.'
        }
        pause { $State.paused=$true; $State.lastStatus='Installs paused; queued update retained.' }
        resume { $State.paused=$false; $State.lastStatus='Installs resumed; queued update keeps its schedule.' }
        cancel { $State.pending=$null; $State.lastStatus='Queued update canceled; running version unchanged.' }
    }
    $State.lastRun = [long]$Request.approvalRun
}

function Assert-VerificationRun($Run, $Jobs, [string]$Repository, [string]$Commit) {
    if ($Run.head_sha -cne $Commit -or $Run.head_branch -cne 'main' -or $Run.head_repository.full_name -ine $Repository -or $Run.path -cne '.github/workflows/verify.yml' -or $Run.event -cne 'push' -or $Run.status -cne 'completed' -or $Run.conclusion -cne 'success') { throw 'A successful main push verification for this exact commit is required.' }
    foreach ($name in @('Windows desktop and Python', 'Backend and PostgreSQL migrations', 'Release gate')) {
        $matches = @($Jobs | Where-Object { $_.name -ceq $name -and $_.conclusion -ceq 'success' })
        if ($matches.Count -ne 1) { throw "Required successful job missing: $name" }
    }
}

function Assert-ApprovalRun($Run, [string]$Repository, [string]$Owner) {
    if ($Run.path -cne '.github/workflows/backend-deployment.yml' -or $Run.event -cne 'workflow_dispatch' -or $Run.head_branch -cne 'main' -or $Run.head_repository.full_name -ine $Repository -or $Run.actor.login -ine $Owner -or $Run.triggering_actor.login -ine $Owner -or $Run.status -cne 'completed' -or $Run.conclusion -cne 'success') { throw 'The request was not successfully approved by the configured owner on main.' }
}

function Get-NewBackendRuns($Settings, [long]$LastRun, [string]$Token) {
    $result = [Collections.Generic.List[object]]::new()
    for ($page=1; $page -le 20; $page++) {
        $response = Invoke-DeploymentApi $Settings.repository "actions/workflows/backend-deployment.yml/runs?event=workflow_dispatch&branch=main&status=success&per_page=100&page=$page" $Token
        $runs = @($response.workflow_runs)
        foreach ($run in $runs) {
            if ([long]$run.id -gt $LastRun -and [DateTimeOffset]::Parse($run.created_at) -gt [DateTimeOffset]::Parse($Settings.acceptAfter)) { $result.Add($run) }
        }
        if ($runs.Count -lt 100 -or @($runs | Where-Object { [long]$_.id -le $LastRun -or [DateTimeOffset]::Parse($_.created_at) -le [DateTimeOffset]::Parse($Settings.acceptAfter) }).Count) { return $result.ToArray() }
    }
    throw 'Too many unprocessed owner operations; review the backlog before continuing.'
}

function Invoke-DeploymentApi([string]$Repository, [string]$Resource, [string]$Token) {
    if ($Repository -cnotmatch '^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$' -or $Resource -notmatch '^[A-Za-z0-9/_?=&.%-]*$') { throw 'Invalid GitHub resource.' }
    $headers = @{ Authorization = "Bearer $Token"; Accept = 'application/vnd.github+json'; 'X-GitHub-Api-Version' = '2022-11-28' }
    $uri = "https://api.github.com/repos/$Repository/" + $Resource
    try { return Invoke-RestMethod -Uri $uri.TrimEnd('/') -Headers $headers -UserAgent ApolloDeployment -TimeoutSec 30 }
    catch [Net.WebException] {
        if ($null -ne $_.Exception.Response -and [int]$_.Exception.Response.StatusCode -in @(401,403)) { throw 'AUTO_GITHUB_ACCESS_FAILED' }
        throw
    }
}

function Save-DeploymentArtifact([string]$Repository, $Artifact, [string]$Token, [string]$Destination, [ValidateRange(1,8589934592)][long]$MaxBytes=536870912) {
    if ($Artifact.expired -or $Artifact.digest -cnotmatch '^sha256:[a-f0-9]{64}$' -or [long]$Artifact.size_in_bytes -gt $MaxBytes -or [string]$Artifact.id -notmatch '^[0-9]+$') { throw 'Expired, oversized or unverifiable artifact.' }
    if (Test-Path -LiteralPath $Destination) { throw 'Artifact destination already exists.' }
    Add-Type -AssemblyName System.Net.Http
    $handler = [Net.Http.HttpClientHandler]::new(); $handler.AllowAutoRedirect = $false
    $client = [Net.Http.HttpClient]::new($handler); $client.Timeout = [TimeSpan]::FromMinutes(5)
    try {
        $request = [Net.Http.HttpRequestMessage]::new([Net.Http.HttpMethod]::Get, "https://api.github.com/repos/$Repository/actions/artifacts/$($Artifact.id)/zip")
        $request.Headers.Authorization = [Net.Http.Headers.AuthenticationHeaderValue]::new('Bearer', $Token)
        $request.Headers.UserAgent.ParseAdd('ApolloDeployment')
        $response = $client.SendAsync($request, [Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
        try {
            if ([int]$response.StatusCode -ne 302) { throw 'Expected the GitHub artifact download redirect.' }
            $location = $response.Headers.Location
            if (!$location.IsAbsoluteUri -or $location.Scheme -cne 'https' -or $location.UserInfo -or !$location.IsDefaultPort) { throw 'Unsafe artifact redirect.' }
        } finally { $response.Dispose(); $request.Dispose() }
        # The short-lived blob URL is used WITHOUT the GitHub Authorization header.
        $response = $client.GetAsync($location, [Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
        try {
            $null = $response.EnsureSuccessStatusCode()
            $stream = $response.Content.ReadAsStreamAsync().GetAwaiter().GetResult()
            $file = [IO.File]::Open($Destination, [IO.FileMode]::CreateNew)
            try {
                $buffer = New-Object byte[] 65536; $total = 0L
                while (($count = $stream.Read($buffer, 0, $buffer.Length)) -gt 0) {
                    $total += $count
                    if ($total -gt $MaxBytes) { throw 'Artifact exceeded download limit.' }
                    $file.Write($buffer, 0, $count)
                }
            } finally { $file.Dispose(); $stream.Dispose() }
        } finally { $response.Dispose() }
        if ((Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash.ToLowerInvariant() -cne $Artifact.digest.Substring(7)) { throw 'GitHub artifact digest mismatch.' }
    } finally { $client.Dispose(); $handler.Dispose() }
}

function Expand-DeploymentArchive([string]$Archive, [string]$Destination, [ValidateRange(1,17179869184)][long]$MaxBytes=1073741824) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if (Test-Path -LiteralPath $Destination) { throw 'Extract into a new directory only.' }
    $null = Assert-LocalDeploymentPath $Destination
    $zip = [IO.Compression.ZipFile]::OpenRead($Archive)
    try {
        $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        $total = 0L
        foreach ($entry in $zip.Entries) {
            $name = $entry.FullName
            if ($name -match '\\|:|^/|[\x00-\x1f]' -or $name -match '(^|/)\.\.?(/|$)' -or $name -match '(^|/)(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])([./]|$)' -or $name -match '[ .](/|$)' -or (($entry.ExternalAttributes -shr 16) -band 0xF000) -eq 0xA000 -or !$seen.Add($name.TrimEnd('/'))) { throw 'Unsafe or duplicate archive entry.' }
            $total += $entry.Length
            if ($total -gt $MaxBytes -or $seen.Count -gt 10000) { throw 'Archive exceeds extraction limits.' }
            $null = Assert-LocalDeploymentPath (Join-Path $Destination $name) $Destination
        }
        [IO.Compression.ZipFile]::ExtractToDirectory($Archive, $Destination)
    } finally { $zip.Dispose() }
}

function Assert-BackendPackage([string]$Directory, $Manifest, [string]$Commit) {
    if ($Manifest.schema -ne 1 -or $Manifest.commit -cne $Commit -or $Manifest.runtime -cne 'win-x64' -or $Manifest.selfContained -ne $true -or !@($Manifest.migrations).Count) { throw 'Invalid backend manifest.' }
    $root = Assert-LocalDeploymentPath $Directory
    $expected = @{}
    foreach ($file in $Manifest.files) {
        if ($file.path -match '\\|:|^/|(^|/)\.\.?(/|$)' -or $expected.ContainsKey($file.path) -or $file.sha256 -cnotmatch '^[a-f0-9]{64}$') { throw 'Invalid file inventory.' }
        $path = Assert-LocalDeploymentPath (Join-Path $root $file.path) $root
        if (!(Test-Path -LiteralPath $path -PathType Leaf) -or (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -cne $file.sha256) { throw 'Published file hash mismatch.' }
        $expected[$file.path] = $true
    }
    $actual = @(Get-ChildItem -LiteralPath $root -File -Recurse -Force)
    if ($actual.Count -ne $expected.Count) { throw 'Unexpected published files.' }
    foreach ($file in $actual) { $null = Assert-LocalDeploymentPath $file.FullName $root }
    foreach ($name in @('Apollo.Server.exe','Apollo.Server.dll','Apollo.Server.runtimeconfig.json','coreclr.dll','appsettings.json','wwwroot/site.css')) {
        if (!$expected.ContainsKey($name)) { throw 'Required self-contained runtime or asset is missing.' }
    }
}

function Invoke-DeploymentSwitch([scriptblock]$SaveJournal, [scriptblock]$Switch, [scriptblock]$Verify, [scriptblock]$Rollback, [scriptblock]$Finish) {
    # Journal is durable before the first service mutation. Never swallow failure.
    & $SaveJournal
    try { & $Switch; & $Verify; & $Finish }
    catch { & $Rollback; throw }
}
