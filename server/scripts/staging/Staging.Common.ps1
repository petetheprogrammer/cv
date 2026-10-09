$ErrorActionPreference = 'Stop'

function Assert-StagingPath([string]$Path, [string]$Within = '') {
    if ($Path -notmatch '^[a-zA-Z]:[\\/]' -or $Path -match '[\x00-\x1f"%]') { throw 'Use a fully qualified local path without control characters, quotes or environment expansions.' }
    $full = [IO.Path]::GetFullPath($Path).TrimEnd('\')
    if ($Within -and !$full.StartsWith(([IO.Path]::GetFullPath($Within).TrimEnd('\') + '\'), [StringComparison]::OrdinalIgnoreCase)) { throw 'Path escapes the selected staging directory.' }
    $item = Get-Item -Force -LiteralPath $full
    while ($item) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Redirected staging paths require manual review.' }
        $item = if ($item -is [IO.DirectoryInfo]) { $item.Parent } else { $item.Directory }
    }
    return $full
}

function Get-StagingPlan([string]$Root, [string]$ReleaseDirectory) {
    $rootPath = Assert-StagingPath $Root
    $release = Assert-StagingPath $ReleaseDirectory (Join-Path $rootPath 'releases')
    $configPath = Assert-StagingPath (Join-Path $rootPath 'apollo-staging.json') $rootPath
    try {
        $config = [IO.File]::ReadAllText($configPath) | ConvertFrom-Json
        $connection = New-Object System.Data.Common.DbConnectionStringBuilder
        $connection.set_ConnectionString([string]$config.ConnectionStrings.Apollo)
        $hostName = [string]$connection.get_Item('Host')
        $port = [int]$connection.get_Item('Port')
        $database = [string]$connection.get_Item('Database')
        $role = [string]$connection.get_Item('Username')
    } catch { throw 'Invalid protected staging configuration; contents withheld.' }
    if ($hostName -ne '127.0.0.1' -or $port -lt 1024 -or $port -gt 65535 -or $port -eq 5432) { throw 'Staging requires a distinct loopback PostgreSQL port.' }
    if ($database -notmatch '^[a-z][a-z0-9_]*$' -or $role -notmatch '^[a-z][a-z0-9_]*$') { throw 'Invalid staging database or role identifier.' }
    $endpoints = @($config.Kestrel.Endpoints.PSObject.Properties)
    if ($endpoints.Count -ne 1) { throw 'Exactly one loopback HTTPS endpoint is required.' }
    $uri = [uri]$endpoints[0].Value.Url
    if ($uri.Scheme -ne 'https' -or $uri.Host -ne '127.0.0.1' -or $uri.Port -lt 1024 -or $uri.Port -eq 5078 -or $config.Urls) { throw 'Only a dedicated IPv4 loopback HTTPS endpoint is accepted.' }
    $data = Assert-StagingPath (Join-Path $rootPath 'pgdata') $rootPath
    if ([IO.File]::ReadAllText((Join-Path $data 'PG_VERSION')).Trim() -ne '17') { throw 'This installer supports the existing PostgreSQL 17 cluster only.' }
    $files = @($config.Security.SigningCertificatePath, $config.Security.EncryptionCertificatePath, $config.Security.LeaseKeyPath)
    $files += @($endpoints[0].Value.Certificate.Path)
    $files += @(Join-Path $rootPath 'https-public.pem')
    foreach ($path in $files) { [void](Assert-StagingPath $path $rootPath) }
    $storage = Assert-StagingPath $config.Storage.ArtifactRoot $rootPath
    $cookies = Assert-StagingPath (Join-Path (Split-Path $config.Security.EncryptionCertificatePath -Parent) 'cookie-keys') $rootPath
    $exe = Assert-StagingPath (Join-Path $release 'Apollo.Server.exe') $rootPath
    # Never return passwords or raw JSON from a plan.
    [pscustomobject]@{Root=$rootPath;Release=$release;Exe=$exe;Config=$configPath;Data=$data;Port=$port;Database=$database;Role=$role;HttpsPort=$uri.Port;PublicCa=(Join-Path $rootPath 'https-public.pem');ReadFiles=$files;Storage=$storage;Cookies=$cookies}
}

function Invoke-StagingProcess([string]$File, [string]$Arguments, [string]$InputText = '', [hashtable]$Environment = @{}, [int]$TimeoutSeconds = 60, [switch]$DiscardOutput) {
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName=$File; $start.Arguments=$Arguments; $start.UseShellExecute=$false; $start.CreateNoWindow=$true
    $start.RedirectStandardInput=$true; $start.RedirectStandardOutput=$true; $start.RedirectStandardError=$true
    foreach ($key in $Environment.Keys) { $start.EnvironmentVariables[$key]=$Environment[$key] }
    $process = New-Object Diagnostics.Process; $process.StartInfo=$start
    [void]$process.Start()
    $stdout=$process.StandardOutput.ReadToEndAsync(); $stderr=$process.StandardError.ReadToEndAsync()
    $process.StandardInput.WriteLine($InputText); $process.StandardInput.Close()
    if (!$process.WaitForExit($TimeoutSeconds * 1000)) { throw 'Staging operation timed out; inspect its process before retrying. Private output withheld.' }
    if ($process.ExitCode) { throw "Staging operation failed (exit $($process.ExitCode)); private output withheld." }
    # pg_ctl's long-lived postgres child can inherit a redirected pipe handle on
    # Windows. A successful pg_ctl exit is sufficient; never wait for that pipe
    # to close before the caller can stop the disposable server.
    if ($DiscardOutput) { return '' }
    if (!$stdout.Wait(5000)) { throw 'Child retained an output handle; refusing an unbounded output wait.' }
    return $stdout.Result.Trim()
}

function Get-StagingRows([string]$PostgresBin, [int]$Port, [string]$Database, [string]$Role, [string]$Password) {
    $options="--host=127.0.0.1 --port=$Port --username=$Role --dbname=$Database --no-psqlrc --no-password --tuples-only --no-align --set=ON_ERROR_STOP=1 --file=-"
    $envs=@{PGPASSWORD=$Password;PGCONNECT_TIMEOUT='10'}
    $psql=Join-Path $PostgresBin 'psql.exe'
    $tables=Invoke-StagingProcess $psql $options "SELECT tablename FROM pg_tables WHERE schemaname='public' ORDER BY tablename;" $envs
    foreach ($table in ($tables -split '\r?\n')) {
        if (!$table) { continue }
        $quoted='"'+$table.Replace('"','""')+'"'
        $sql='SELECT count(*)::text || ''|'' || coalesce(md5(string_agg(md5(row_to_json(t)::text), '''' ORDER BY md5(row_to_json(t)::text))), md5('''')) FROM public.'+$quoted+' t;'
        $parts=(Invoke-StagingProcess $psql $options $sql $envs) -split '\|'
        [pscustomobject]@{Table=$table;Rows=[int64]$parts[0];Fingerprint=$parts[1]}
    }
}

function Assert-StagingRowsEqual($Before, $After) {
    if (@($Before).Count -ne @($After).Count) { throw 'Restored table inventory differs.' }
    foreach ($item in $Before) {
        $found=@($After | Where-Object { $_.Table -eq $item.Table })
        if ($found.Count -ne 1 -or $found[0].Rows -ne $item.Rows -or $found[0].Fingerprint -ne $item.Fingerprint) { throw 'Table row count/content fingerprint differs; no row contents logged.' }
    }
}
