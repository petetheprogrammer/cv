param([Parameter(Mandatory=$true)]$Plan, [Parameter(Mandatory=$true)][string]$InstallDirectory)
$ErrorActionPreference='Stop'
function Xml([string]$Value) { [Security.SecurityElement]::Escape($Value) }
$dbId='ApolloLicensingDatabase'; $appId='ApolloLicensingBackend'
$pg=Join-Path $InstallDirectory 'pgsql\bin'
$data=Xml $Plan.Data
$database=@"
<service>
  <id>$dbId</id><name>$dbId</name>
  <description>Existing isolated Apollo licensing PostgreSQL; loopback only.</description>
  <executable>$(Xml (Join-Path $pg 'postgres.exe'))</executable>
  <startarguments>-D &quot;$data&quot; -h 127.0.0.1 -p $($Plan.Port) -c log_min_error_statement=panic</startarguments>
  <stopexecutable>$(Xml (Join-Path $pg 'pg_ctl.exe'))</stopexecutable>
  <stoparguments>-D &quot;$data&quot; -m fast -w -t 60 stop</stoparguments>
  <workingdirectory>$data</workingdirectory>
  <startmode>Manual</startmode><stoptimeout>90sec</stoptimeout>
  <logpath>$(Xml (Join-Path $Plan.Root 'service-logs\database'))</logpath>
  <log mode="roll-by-size"><sizeThreshold>10240</sizeThreshold><keepFiles>5</keepFiles></log>
</service>
"@
$backend=@"
<service>
  <id>$appId</id><name>$appId</name>
  <description>Existing Apollo licensing-staging release; loopback HTTPS only.</description>
  <executable>$(Xml $Plan.Exe)</executable>
  <workingdirectory>$(Xml $Plan.Release)</workingdirectory>
  <env name="APOLLO_SERVER_CONFIG" value="$(Xml $Plan.Config)"/>
  <env name="ASPNETCORE_ENVIRONMENT" value="Production"/>
  <env name="DOTNET_PROCESSOR_COUNT" value="2"/>
  <startmode>Manual</startmode><stoptimeout>60sec</stoptimeout>
  <logpath>$(Xml (Join-Path $Plan.Root 'service-logs\backend'))</logpath>
  <log mode="roll-by-size"><sizeThreshold>10240</sizeThreshold><keepFiles>5</keepFiles></log>
</service>
"@
[pscustomobject]@{Database=$database;Backend=$backend}
