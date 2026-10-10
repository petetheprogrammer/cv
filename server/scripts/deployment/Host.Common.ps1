. "$PSScriptRoot/Deployment.Common.ps1"
. "$PSScriptRoot/../PublicHostingTransition.Common.ps1"

function Get-BackendHostContext($Settings, [string]$Candidate = '') {
    if (@(Get-ChildItem Env: | Where-Object Name -match '^(ConnectionStrings|Security|Storage|Kestrel|Discord|Bootstrap|AccountMail|PublicHosting)__').Count) { throw 'Remove application environment overrides before deployment.' }
    $root = Assert-LocalDeploymentPath $Settings.root
    $configPath = Assert-LocalDeploymentPath (Join-Path $root 'apollo-staging.json') $root
    $config = Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json
    if (($config.PSObject.Properties.Name -contains 'Bootstrap') -and $config.Bootstrap) { throw 'Owner bootstrap is forbidden during deployment.' }
    if ($config.Security.Issuer -cne 'https://api.sleetvision.com/' -or $config.PublicHosting.Host -cne 'api.sleetvision.com') { throw 'Unexpected public authority.' }
    $arguments = @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$PSScriptRoot/../Test-PublicHostingPreflight.ps1",'-ConfigPath',$configPath)
    if ($Candidate) { $arguments += @('-CandidateDirectory', $Candidate) }
    & powershell.exe @arguments | Out-Null
    if ($LASTEXITCODE) { throw 'Public hosting configuration preflight failed.' }
    $service = Get-CimInstance Win32_Service -Filter "Name='ApolloLicensingStaging'"
    if ($service.PathName -notmatch '^"([^\"]+\\Apollo.Server.exe)"$' -or $service.StartName -ine 'NT SERVICE\ApolloLicensingStaging') { throw 'Unexpected backend service identity or executable.' }
    $previous = Assert-LocalDeploymentPath $Matches[1] (Join-Path $root 'releases')
    $environment = @((Get-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Services\ApolloLicensingStaging' -Name Environment).Environment)
    if ($environment.Count -ne 1 -or $environment[0] -cne ('APOLLO_SERVER_CONFIG=' + $configPath)) { throw 'Unexpected backend service environment.' }
    $connection = [System.Data.Common.DbConnectionStringBuilder]::new()
    $connection.set_ConnectionString([string]$config.ConnectionStrings.Apollo)
    foreach ($path in @($config.Security.SigningCertificatePath, $config.Security.EncryptionCertificatePath, $config.Security.LeaseKeyPath)) { $null = Assert-LocalDeploymentPath $path $root }
    $hashes = @{}
    foreach ($name in @('apollo-staging.json','sign.pfx','encrypt.pfx','https.pfx','lease.pem','https-public.pem')) {
        $path = Assert-LocalDeploymentPath (Join-Path $root $name) $root
        $hashes[$name] = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }
    $postgres = Assert-LocalDeploymentPath $Settings.postgresRoot
    foreach ($tool in @('psql','pg_dump','pg_restore')) {
        if (!(Test-Path -LiteralPath (Join-Path $postgres "bin/$tool.exe") -PathType Leaf)) { throw 'Installed PostgreSQL operational tools are required.' }
    }
    return @{root=$root;config=$config;connection=$connection;previous=$previous;hashes=$hashes;postgres=$postgres}
}

function Test-BackendHealth([string]$Root) {
    foreach ($endpoint in @('live','ready')) {
        $expected = if ($endpoint -eq 'live') {'{"status":"ok"}'} else {'{"status":"ready"}'}
        $response = & curl.exe --silent --fail --max-time 3 --cacert (Join-Path $Root 'https-public.pem') "https://localhost:7443/health/$endpoint"
        if ($LASTEXITCODE -ne 0 -or $response -cne $expected) { return $false }
    }
    return $true
}

function Wait-BackendHealth([string]$Root) {
    for ($attempt=0; $attempt -lt 20; $attempt++) {
        if (Test-BackendHealth $Root) { return }
        Start-Sleep -Milliseconds 500
    }
    throw 'Backend readiness did not recover.'
}

function Assert-BackendPreservation($Context, $Adjacent, [string]$LeaseKey) {
    foreach ($name in $Context.hashes.Keys) {
        if ((Get-FileHash -LiteralPath (Join-Path $Context.root $name)).Hash -cne $Context.hashes[$name]) { throw 'Protected configuration or signing material changed.' }
    }
    foreach ($name in $Adjacent.Keys) {
        $service = Get-CimInstance Win32_Service -Filter "Name='$name'"
        if ($service.State -ne 'Running' -or $service.ProcessId -ne $Adjacent[$name]) { throw 'An adjacent service changed during deployment.' }
    }
    $backend = Get-CimInstance Win32_Service -Filter "Name='ApolloLicensingStaging'"
    foreach ($port in @(7443,7444,15432)) {
        $listeners = @(Get-NetTCPConnection -State Listen -LocalPort $port -ErrorAction Stop)
        if (!$listeners.Count -or @($listeners | Where-Object LocalAddress -ne '127.0.0.1').Count) { throw 'A listener escaped loopback.' }
        if ($port -ne 15432 -and @($listeners | Where-Object OwningProcess -ne $backend.ProcessId).Count) { throw 'The backend does not own its expected listeners.' }
    }
    $observed = Test-PublicLicensingOrigin (Join-Path $Context.root 'https-public.pem')
    if (($observed | ConvertTo-Json -Compress) -cne $LeaseKey) { throw 'Public lease authority changed.' }
}

function Set-BackendExecutable([string]$Executable) {
    # Use the same quoting contract as the existing staging service installer.
    & "$env:SystemRoot/System32/sc.exe" config ApolloLicensingStaging binPath= ('\"' + $Executable + '\"') | Out-Null
    if ($LASTEXITCODE) { throw 'Backend service executable switch failed.' }
}

function Restore-BackendTransaction($Settings, [string]$JournalPath) {
    $journal = Get-Content -LiteralPath $JournalPath -Raw | ConvertFrom-Json
    if ([string]$journal.approvalRun -notmatch '^[1-9][0-9]*$') { throw 'Invalid recovery journal.' }
    $context = Get-BackendHostContext $Settings
    $previous = Assert-LocalDeploymentPath $journal.previous (Join-Path $context.root 'releases')
    if ((Get-FileHash -LiteralPath $previous).Hash -cne $journal.previousExeHash -or (Get-FileHash -LiteralPath (Join-Path (Split-Path $previous -Parent) 'Apollo.Server.dll')).Hash -cne $journal.previousDllHash) { throw 'Previous release changed; recovery needs local inspection.' }
    if ($context.previous -ine $previous -and $context.previous -ine $journal.candidate) { throw 'Another deployment changed the backend service.' }
    $service = Get-Service ApolloLicensingStaging
    if ($service.Status -ne 'Stopped') { Stop-Service ApolloLicensingStaging; $service.WaitForStatus('Stopped',[TimeSpan]::FromSeconds(45)) }
    Set-BackendExecutable $previous
    Start-Service ApolloLicensingStaging
    Wait-BackendHealth $context.root
    $null = Test-PublicLicensingOrigin (Join-Path $context.root 'https-public.pem')
    Write-DeploymentJson ($JournalPath + '.recovered.json') @{recoveredAt=[DateTimeOffset]::UtcNow.ToString('o');previous=$previous}
    $completed = Join-Path (Split-Path $JournalPath -Parent) "completed-$($journal.approvalRun).json"
    if (Test-Path -LiteralPath $completed) { [IO.File]::Delete($completed) }
    [IO.File]::Delete($JournalPath)
}

function Invoke-PublicBackendInstall($Settings, $Request, [string]$RequestDirectory, [string]$AgentHome, [scriptblock]$StillApproved, $Operation=$null) {
    $root = Assert-LocalDeploymentPath $Settings.root
    $manifest = Get-Content -LiteralPath (Join-Path $RequestDirectory "server-$($Request.commit).json") -Raw | ConvertFrom-Json
    $archive = Join-Path $RequestDirectory "server-$($Request.commit).zip"
    if ((Get-FileHash -LiteralPath $archive).Hash.ToLowerInvariant() -cne $manifest.archiveSha256) { throw 'Approved archive checksum mismatch.' }
    $releaseParent = Join-Path $root ("releases/auto-$($Request.commit)-" + [guid]::NewGuid().ToString('N'))
    Expand-DeploymentArchive $archive $releaseParent
    Protect-DeploymentDirectory $releaseParent
    $candidateDirectory = Join-Path $releaseParent "server-$($Request.commit)"
    Assert-BackendPackage $candidateDirectory $manifest $Request.commit
    $candidate = Join-Path $candidateDirectory 'Apollo.Server.exe'
    $context = Get-BackendHostContext $Settings $candidateDirectory
    if (!(Test-BackendHealth $root)) { throw 'The current backend must be healthy before deployment.' }
    $lease = (Test-PublicLicensingOrigin (Join-Path $root 'https-public.pem')) | ConvertTo-Json -Compress
    $adjacent = @{}
    foreach ($name in @('ApolloLicensingStagingDb','Cloudflared','SleetVisionUpdateStaging')) {
        $service = Get-CimInstance Win32_Service -Filter "Name='$name'"
        if ($service.State -ne 'Running') { throw 'An adjacent service is not healthy.' }
        $adjacent[$name] = $service.ProcessId
    }
    $priorPassword = $env:PGPASSWORD
    try {
        $env:PGPASSWORD = $context.connection.get_Item('password')
        $pgArguments = @('-h','127.0.0.1','-p','15432','-U',$context.connection.get_Item('username'),'-d','apollo_staging','-w')
        $migrations = @('SELECT "MigrationId" FROM "__EFMigrationsHistory" ORDER BY "MigrationId";' | & "$($context.postgres)/bin/psql.exe" @pgArguments -X -t -A -v ON_ERROR_STOP=1)
        if ($LASTEXITCODE) { throw 'AUTO_SCHEMA_QUERY_FAILED' }
        if ($null -eq $Operation -and ($migrations -join "`n") -cne (@($manifest.migrations | Sort-Object) -join "`n")) { throw 'AUTO_SCHEMA_CHANGE_BLOCKED' }
        $backup = Join-Path $root ('backups/auto-' + [guid]::NewGuid().ToString('N'))
        $null = New-Item -ItemType Directory -Path $backup
        Protect-DeploymentDirectory $backup
        foreach ($name in @('apollo-staging.json','sign.pfx','encrypt.pfx','https.pfx','lease.pem','https-public.pem','cookie-keys')) {
            $path = Assert-LocalDeploymentPath (Join-Path $root $name) $root
            Copy-Item -LiteralPath $path -Destination $backup -Recurse
        }
        if ($null -ne $Operation) {
            Prepare-HostMaintenance $context $candidate $backup $Settings $Operation $AgentHome
        } else {
        # Online consistent dump: no stop of PostgreSQL, no migration or row reset.
        $dumpArguments = $pgArguments + @('-Fc','-f',(Join-Path $backup 'database.dump'))
        $quoted = ($dumpArguments | ForEach-Object {'"' + ($_ -replace '(\\*)"','$1$1\"' -replace '(\\+)$','$1$1') + '"'}) -join ' '
        $dump = Start-Process -FilePath "$($context.postgres)/bin/pg_dump.exe" -ArgumentList $quoted -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $backup 'dump.stdout.log') -RedirectStandardError (Join-Path $backup 'dump.stderr.log')
        if (!$dump.WaitForExit(120000)) { $dump.Kill(); throw 'Backup timed out; current service was not stopped.' }
        if ($dump.ExitCode) { throw 'Database backup failed; inspect protected logs.' }
        & "$($context.postgres)/bin/pg_restore.exe" --list (Join-Path $backup 'database.dump') *> (Join-Path $backup 'archive-list.log')
        if ($LASTEXITCODE) { throw 'Database archive listing failed.' }
        Write-DeploymentJson (Join-Path $backup 'receipt.json') @{commit=$Request.commit;approvalRun=$Request.approvalRun;dumpSha256=(Get-FileHash -LiteralPath (Join-Path $backup 'database.dump')).Hash;restoreTested=$false;schemaChanged=$false;previous=$context.previous;createdAt=[DateTimeOffset]::UtcNow.ToString('o')}
        }
    } finally { $env:PGPASSWORD = $priorPassword }
    # Avoid a late download/backup beginning an install after the window closes.
    if (!(Test-DeploymentDue $Request $false) -or !(& $StillApproved)) { return @{status='deferred';backup=$backup} }
    Assert-BackendPackage $candidateDirectory $manifest $Request.commit
    $acl = Get-Acl -LiteralPath $releaseParent
    $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new('NT SERVICE\ApolloLicensingStaging','ReadAndExecute','ContainerInherit,ObjectInherit','None','Allow'))
    Set-Acl -LiteralPath $releaseParent -AclObject $acl
    Assert-BackendPreservation $context $adjacent $lease
    if (!(Test-DeploymentDue $Request $false) -or !(& $StillApproved)) { return @{status='deferred';backup=$backup} }
    $journalPath = Join-Path $AgentHome 'transaction.json'
    if ($null -ne $Operation) {
        Apply-HostMaintenance $context $candidate $backup $AgentHome $Operation
        Assert-BackendPreservation $context $adjacent $lease
        if ($Operation.action -eq 'register') {
            $result=@{status='registered';commit=$Request.commit;approvalRun=$Request.approvalRun;backup=$backup;completedAt=[DateTimeOffset]::UtcNow.ToString('o')}
            Write-DeploymentJson (Join-Path $AgentHome "completed-$($Request.approvalRun).json") $result
            [IO.File]::Delete((Join-Path $AgentHome 'maintenance.json'))
            return $result
        }
    }
    $journal = @{previous=$context.previous;candidate=$candidate;previousExeHash=(Get-FileHash -LiteralPath $context.previous).Hash;previousDllHash=(Get-FileHash -LiteralPath (Join-Path (Split-Path $context.previous -Parent) 'Apollo.Server.dll')).Hash;approvalRun=$Request.approvalRun}
    Invoke-DeploymentSwitch -SaveJournal { Write-DeploymentJson $journalPath $journal } -Switch {
        Stop-Service ApolloLicensingStaging
        (Get-Service ApolloLicensingStaging).WaitForStatus('Stopped',[TimeSpan]::FromSeconds(45))
        Set-BackendExecutable $candidate
        Start-Service ApolloLicensingStaging
    } -Verify {
        Wait-BackendHealth $root
        Assert-BackendPreservation $context $adjacent $lease
    } -Rollback { Restore-BackendTransaction $Settings $journalPath } -Finish {
        Write-DeploymentJson (Join-Path $backup 'deployed.json') @{commit=$Request.commit;approvalRun=$Request.approvalRun;previous=$context.previous;candidate=$candidate;deployedAt=[DateTimeOffset]::UtcNow.ToString('o');healthVerified=$true}
        Write-DeploymentJson (Join-Path $AgentHome "completed-$($Request.approvalRun).json") @{status='deployed';commit=$Request.commit;approvalRun=$Request.approvalRun;backup=$backup;candidate=$candidate;exeHash=(Get-FileHash -LiteralPath $candidate).Hash;dllHash=(Get-FileHash -LiteralPath (Join-Path $candidateDirectory 'Apollo.Server.dll')).Hash;deployedAt=[DateTimeOffset]::UtcNow.ToString('o')}
        [IO.File]::Delete($journalPath)
        if ($null -ne $Operation) { [IO.File]::Delete((Join-Path $AgentHome 'maintenance.json')) }
    }
    return @{status='deployed';commit=$Request.commit;approvalRun=$Request.approvalRun;backup=$backup;candidate=$candidate;exeHash=(Get-FileHash -LiteralPath $candidate).Hash;dllHash=(Get-FileHash -LiteralPath (Join-Path $candidateDirectory 'Apollo.Server.dll')).Hash;deployedAt=[DateTimeOffset]::UtcNow.ToString('o')}
}
