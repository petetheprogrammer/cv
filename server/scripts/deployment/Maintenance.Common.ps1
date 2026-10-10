. "$PSScriptRoot/HostOperations.Common.ps1"

function Invoke-MaintenanceProcess([string]$Executable, [string[]]$Arguments, [string]$LogDirectory, [int]$Seconds=180) {
    $null = Assert-LocalDeploymentPath $Executable
    $quoted = ($Arguments | ForEach-Object {'"' + ($_ -replace '(\\*)"','$1$1\"' -replace '(\\+)$','$1$1') + '"'}) -join ' '
    $id = [guid]::NewGuid().ToString('N')
    $p = Start-Process -FilePath $Executable -ArgumentList $quoted -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $LogDirectory "$id.out") -RedirectStandardError (Join-Path $LogDirectory "$id.err")
    try {
        $null=$p.Handle
        if (!$p.WaitForExit($Seconds*1000)) { $p.Kill(); $p.WaitForExit(); throw 'AUTO_MAINTENANCE_TIMEOUT' }
        $p.Refresh()
        if ($p.ExitCode -ne 0) {
            $safe=@{
                schema_approval_required='schema_approval';schema_manual_review='schema_review'
                schema_history_mismatch='schema_history';audit_owner_unavailable='owner_unavailable'
                release_metadata_conflict='release_conflict';package_signature='package_signature'
                data_preservation_failed='preservation_failed';product_unavailable='product_unavailable'
            }
            $code=''
            try {
                $errorFile=Join-Path $LogDirectory "$id.err"
                if ((Get-Item -LiteralPath $errorFile).Length -lt 4096) {
                    $errorValue=Get-Content -LiteralPath $errorFile -Raw | ConvertFrom-Json
                    if ($safe.ContainsKey([string]$errorValue.error)) {$code=$safe[[string]$errorValue.error]}
                }
            } catch {}
            if ($code) {throw ('AUTO_'+$code.ToUpperInvariant())}
            throw 'AUTO_MAINTENANCE_FAILED'
        }
    } finally { $p.Dispose() }
}

function Prepare-HostMaintenance($Context, [string]$Candidate, [string]$Backup, $Settings, $Operation, [string]$AgentHome) {
    # Nothing from the remote request may choose a database, SQL, private key or audit owner.
    $config = Join-Path $Context.root 'apollo-staging.json'
    $bin = Join-Path $Context.postgres 'bin'
    foreach ($tool in @('initdb','pg_ctl','createdb','pg_restore')) {
        $null = Assert-LocalDeploymentPath (Join-Path $bin "$tool.exe") $Context.postgres
        if (!(Test-Path -LiteralPath (Join-Path $bin "$tool.exe") -PathType Leaf)) { throw 'AUTO_POSTGRES_TOOLS' }
    }
    $requestPath = Join-Path $Backup 'maintenance-request.json'
    Write-DeploymentJson $requestPath @{
        schema=1;allowAdditiveSchema=$Operation.allowAdditiveSchema;packages=@($Operation.packages)
        publisherSpki=$Settings.publisherSpki;auditOwnerId=$Settings.auditOwnerId;approvalRun=$Operation.approvalRun
    }
    $dump = Join-Path $Backup 'database.dump'
    $snapshot = Join-Path $Backup 'snapshot.json'
    Invoke-MaintenanceProcess $Candidate @('--maintenance','backup',$config,$bin,$dump,$snapshot) $Backup
    # The rehearsal uses a newly initialized cluster, never the live PostgreSQL service.
    $rehearsal = Join-Path $Backup 'rehearsal'
    $null = New-Item -ItemType Directory -Path $rehearsal
    $data = Join-Path $rehearsal 'data'
    $passwordFile = Join-Path $rehearsal 'init-password'
    $password = [guid]::NewGuid().ToString('N')+[guid]::NewGuid().ToString('N')
    [IO.File]::WriteAllText($passwordFile,$password)
    # initdb drops administrator privileges; grant only this process identity access.
    $acl=Get-Acl -LiteralPath $rehearsal
    $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.WindowsIdentity]::GetCurrent().User,'FullControl','ContainerInherit,ObjectInherit','None','Allow'))
    Set-Acl -LiteralPath $rehearsal -AclObject $acl
    $listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
    $listener.Start(); $port=$listener.LocalEndpoint.Port; $listener.Stop()
    $priorPassword=$env:PGPASSWORD
    $started=$false
    try {
        Invoke-MaintenanceProcess (Join-Path $bin 'initdb.exe') @('-D',$data,'-U','postgres',"--pwfile=$passwordFile",'--auth=scram-sha-256','--encoding=UTF8','--locale=C') $rehearsal
        [IO.File]::Delete($passwordFile)
        Write-DeploymentJson (Join-Path $AgentHome 'rehearsal.json') @{data=$data;backup=$Backup}
        # Cleanup attempts pg_ctl even if start returns an uncertain/timeout result.
        $started=$true
        Invoke-MaintenanceProcess (Join-Path $bin 'pg_ctl.exe') @('-D',$data,'-l',(Join-Path $rehearsal 'postgres.log'),'-o',"-h 127.0.0.1 -p $port",'-w','start') $rehearsal
        $env:PGPASSWORD=$password
        $pg=@('-h','127.0.0.1','-p',"$port",'-U','postgres','-w')
        Invoke-MaintenanceProcess (Join-Path $bin 'createdb.exe') ($pg+@('rehearsal')) $rehearsal
        Invoke-MaintenanceProcess (Join-Path $bin 'pg_restore.exe') ($pg+@('--exit-on-error','--no-owner','--no-acl','-d','rehearsal',$dump)) $rehearsal
        $testConfig=Join-Path $rehearsal 'config.json'
        Write-DeploymentJson $testConfig @{ConnectionStrings=@{Apollo="Host=127.0.0.1;Port=$port;Username=postgres;Password=$password;Database=rehearsal"}}
        Invoke-MaintenanceProcess $Candidate @('--maintenance','verify-restore',$testConfig,$snapshot) $rehearsal
        Invoke-MaintenanceProcess $Candidate @('--maintenance','apply',$testConfig,$requestPath,(Join-Path $rehearsal 'first.json')) $rehearsal
        Invoke-MaintenanceProcess $Candidate @('--maintenance','apply',$testConfig,$requestPath,(Join-Path $rehearsal 'repeat.json')) $rehearsal
        $repeat=Get-Content -LiteralPath (Join-Path $rehearsal 'repeat.json') -Raw | ConvertFrom-Json
        if (@($repeat.migrationsApplied).Count -or @($repeat.releases | Where-Object created).Count -or !$repeat.originalDataPreserved) { throw 'AUTO_MAINTENANCE_REPEAT' }
    } finally {
        $env:PGPASSWORD=$priorPassword
        if (Test-Path -LiteralPath $passwordFile) { [IO.File]::Delete($passwordFile) }
        if ($started) {
            Invoke-MaintenanceProcess (Join-Path $bin 'pg_ctl.exe') @('-D',$data,'-m','fast','-w','stop') $rehearsal
            [IO.File]::Delete((Join-Path $AgentHome 'rehearsal.json'))
        }
    }
    Write-DeploymentJson (Join-Path $Backup 'receipt.json') @{
        commit=$Operation.commit;approvalRun=$Operation.approvalRun;restoreTested=$true
        dumpSha256=(Get-FileHash -LiteralPath $dump).Hash;createdAt=[DateTimeOffset]::UtcNow.ToString('o')
    }
}

function Restore-HostRehearsal($Settings,[string]$AgentHome) {
    $journal=Join-Path $AgentHome 'rehearsal.json'
    if (!(Test-Path -LiteralPath $journal)) { return }
    $value=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
    $backup=Assert-LocalDeploymentPath $value.backup (Join-Path $Settings.root 'backups')
    $data=Assert-LocalDeploymentPath $value.data $backup
    if ($data -ine (Join-Path $backup 'rehearsal/data')) {throw 'AUTO_REHEARSAL_PATH'}
    $pg=Assert-LocalDeploymentPath (Join-Path $Settings.postgresRoot 'bin/pg_ctl.exe') $Settings.postgresRoot
    & $pg -D $data status *> (Join-Path $backup 'rehearsal-status.log')
    if ($LASTEXITCODE -eq 0) {Invoke-MaintenanceProcess $pg @('-D',$data,'-m','fast','-w','stop') $backup}
    elseif ($LASTEXITCODE -ne 3) {throw 'AUTO_REHEARSAL_RECOVERY'}
    [IO.File]::Delete($journal)
}

function Apply-HostMaintenance($Context, [string]$Candidate, [string]$Backup, [string]$AgentHome, $Operation) {
    # Durable intent survives interruption. Never automatically restore an old database
    # over new customer activity. Reapplying this exact operation is idempotent.
    $journal=Join-Path $AgentHome 'maintenance.json'
    Write-DeploymentJson $journal @{approvalRun=$Operation.approvalRun;commit=$Operation.commit;backup=$Backup;state='applying'}
    Invoke-MaintenanceProcess $Candidate @('--maintenance','apply',(Join-Path $Context.root 'apollo-staging.json'),(Join-Path $Backup 'maintenance-request.json'),(Join-Path $Backup 'applied.json')) $Backup
    Write-DeploymentJson $journal @{approvalRun=$Operation.approvalRun;commit=$Operation.commit;backup=$Backup;state='applied'}
}
