param(
 [Parameter(Mandatory=$true)][string]$Config,
 [Parameter(Mandatory=$true)][string]$QueueDirectory,
 [switch]$WatchOnly,
 [switch]$NoWindow
)
$ErrorActionPreference='Stop'
$repository=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$python=Join-Path $repository '.deps/ApolloTraining/Scripts/python.exe'
if(-not(Test-Path -LiteralPath $python)){throw 'Apollo training environment is not installed.'}
$resolvedConfig=(Resolve-Path -LiteralPath $Config).Path
$null=New-Item -ItemType Directory -Path $QueueDirectory -Force
$resolvedQueue=(Resolve-Path -LiteralPath $QueueDirectory).Path
function Read-QueueJson([string]$Path){
 for($attempt=0;$attempt -lt 3;$attempt++){
  try{if(Test-Path -LiteralPath $Path){return (Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json)};return $null}catch{Start-Sleep -Milliseconds 50}
 }
 return $null
}
function Test-QueueProcess($ProcessId,$RecordedUtc){
 if(-not $ProcessId){return $false}
 try{
  $running=Get-Process -Id ([int]$ProcessId) -ErrorAction SilentlyContinue
  if(-not $running -or $running.ProcessName -notin @('python','pythonw')){return $false}
  if($RecordedUtc -and $running.StartTime.ToUniversalTime() -gt ([DateTimeOffset]::Parse([string]$RecordedUtc).UtcDateTime.AddSeconds(5))){return $false}
  return $true
 }catch{return $false}
}
function Quote-QueueArgument([string]$Value){
 # Escape trailing backslashes before quoting a Windows process argument.
 if($Value.Contains('"')){throw 'Unexpected quote in a process argument.'}
 return '"'+([regex]::Replace($Value,'(\\+)$','$1$1'))+'"'
}
if(-not $WatchOnly){
 $statusPath=Join-Path $resolvedQueue 'queue-status.json'
 $status=Read-QueueJson $statusPath
 $launchPath=Join-Path $resolvedQueue 'launcher-status.json'
 $launch=Read-QueueJson $launchPath
 $queueAlive=Test-QueueProcess $status.pid $status.started_utc
 $childAlive=Test-QueueProcess $status.child_pid $status.updated_utc
 $launchAlive=Test-QueueProcess $launch.pid $launch.started_utc
 if($queueAlive -or $childAlive -or $launchAlive){
  Write-Output ('Existing queue/worker is still running. Queue PID: {0}; worker PID: {1}; starting PID: {2}' -f $status.pid,$status.child_pid,$launch.pid)
 }elseif($status.state -eq 'complete'){
  $frozen=Read-QueueJson (Join-Path $resolvedQueue 'resolved-config.json')
  $requested=Read-QueueJson $resolvedConfig
  if(-not $frozen -or -not $requested -or (($frozen | ConvertTo-Json -Depth 100 -Compress) -ne ($requested | ConvertTo-Json -Depth 100 -Compress))){
   throw 'This completed queue has a different or missing frozen configuration. Use a new queue directory.'
  }
  Write-Output 'This queue is already complete. Opening its saved results.'
 }else{
  $stamp=(Get-Date -Format 'yyyyMMdd-HHmmssfff')+'-'+([guid]::NewGuid().ToString('N').Substring(0,6))
  $stdout=Join-Path $resolvedQueue ($stamp+'-queue.log')
  $stderr=Join-Path $resolvedQueue ($stamp+'-queue-errors.log')
  $arguments=@('-u',(Quote-QueueArgument (Join-Path $PSScriptRoot 'training_queue.py')),'--config',(Quote-QueueArgument $resolvedConfig),'--queue-dir',(Quote-QueueArgument $resolvedQueue))
  $process=Start-Process -FilePath $python -ArgumentList $arguments -WorkingDirectory $repository -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
  $record=@{schema='apollo.queue-launcher/1';pid=$process.Id;started_utc=[DateTime]::UtcNow.ToString('o');stdout=$stdout;stderr=$stderr}
  $temporary=$launchPath+'.tmp'
  $record | ConvertTo-Json | Set-Content -LiteralPath $temporary -Encoding UTF8
  Move-Item -LiteralPath $temporary -Destination $launchPath -Force
  Write-Output ('Queue process: '+$process.Id)
  Write-Output ('Queue errors: '+$stderr)
 }
}
if(-not $NoWindow){
 # The visible window is the training progress terminal requested by the user.
 $arguments=@('-NoProfile','-ExecutionPolicy','Bypass','-File',(Quote-QueueArgument (Join-Path $PSScriptRoot 'watch_queue.ps1')),'-QueueDirectory',(Quote-QueueArgument $resolvedQueue))
 Start-Process -FilePath 'powershell.exe' -ArgumentList $arguments -WorkingDirectory $repository -WindowStyle Normal
}
