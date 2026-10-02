param([string]$PostgresBin = '', [string]$Container = '')
$ErrorActionPreference = 'Stop'
if ($env:APOLLO_TEST_DATABASE_IS_DISPOSABLE -ne 'true') { throw 'Disposable test database flag is required.' }
$parts = @{}
foreach ($part in ($env:APOLLO_TEST_PG_CONNECTION -split ';')) { $pair=$part -split '=',2; if($pair.Count -eq 2){$parts[$pair[0]]=$pair[1]} }
if ($parts.Host -notin @('127.0.0.1','localhost') -or $parts.Database -ne 'postgres') { throw 'Only a loopback disposable cluster is accepted.' }
$source = 'apollo_backup_test_' + [guid]::NewGuid().ToString('N')
$restored = 'apollo_restore_test_' + [guid]::NewGuid().ToString('N')
$temp = Join-Path ([IO.Path]::GetTempPath()) ('apollo-backup-test-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temp | Out-Null
$dump = if ($Container) { "/tmp/$source.dump" } else { Join-Path $temp 'fixture.dump' }
$oldPassword=$env:PGPASSWORD
$env:PGPASSWORD=$parts.Password
function Pg([string]$tool, [string[]]$arguments) {
    if ($Container) { & docker exec -e "PGPASSWORD=$env:PGPASSWORD" $Container $tool @arguments }
    else { & (Join-Path $PostgresBin $tool) @arguments }
    if ($LASTEXITCODE -ne 0) { throw "$tool failed" }
}
$port=if($Container){'5432'}else{$parts.Port}
$common=@('--host=127.0.0.1',"--port=$port","--username=$($parts.Username)")
try {
    Pg 'createdb' ($common+@($source)); Pg 'createdb' ($common+@($restored))
    Pg 'psql' ($common+@("--dbname=$source",'--no-psqlrc','--set=ON_ERROR_STOP=1','--command=CREATE TABLE recovery_fixture (id integer PRIMARY KEY, value text NOT NULL); INSERT INTO recovery_fixture VALUES (1,''original''),(2,''restored''),(3,''verified'');'))
    Pg 'pg_dump' ($common+@("--dbname=$source",'--format=custom',"--file=$dump"))
    Pg 'pg_restore' ($common+@("--dbname=$restored",'--exit-on-error','--no-owner',$dump))
    $result=Pg 'psql' ($common+@("--dbname=$restored",'--no-psqlrc','--tuples-only','--no-align','--command=SELECT count(*) FROM recovery_fixture;'))
    if (($result -join '').Trim() -ne '3') { throw 'Restored data did not match the fixture.' }
    Write-Output 'Backup/restore roundtrip: PASS (3 fixture rows in a newly created isolated database).'
} finally {
    # These two names are constructed here, never supplied by a caller.
    Pg 'dropdb' ($common+@('--if-exists',$source)); Pg 'dropdb' ($common+@('--if-exists',$restored))
    $env:PGPASSWORD=$oldPassword
}
