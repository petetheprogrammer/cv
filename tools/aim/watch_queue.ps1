param(
 [Parameter(Mandatory=$true)][string]$QueueDirectory,
 [switch]$Once
)
$ErrorActionPreference='Stop'
$statusPath=Join-Path $QueueDirectory 'queue-status.json'
$cancelPath=Join-Path $QueueDirectory 'cancel.request'
$opened=[DateTime]::UtcNow
if(-not $Once){try{$Host.UI.RawUI.WindowTitle='Apollo - Overwatch training queue'}catch{}}
function Read-QueueJson([string]$Path){
 try{if($Path -and (Test-Path -LiteralPath $Path)){return (Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json)}}catch{}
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
function Find-WorkerProgress($Status){
 $command=@($Status.command)
 $outputIndex=[Array]::IndexOf($command,'--output')
 if($outputIndex -lt 0 -or $outputIndex+1 -ge $command.Count){return $null}
 $destination=[string]$command[$outputIndex+1]
 if($command.Count -gt 2 -and [IO.Path]::GetFileName([string]$command[2]) -eq 'compare_team_models.py'){
  return Join-Path ([IO.Path]::GetDirectoryName($destination)) ([IO.Path]::GetFileNameWithoutExtension($destination)+'-status.json')
 }
 return Join-Path $destination 'status.json'
}
while($true){
 $status=Read-QueueJson $statusPath
 $launch=Read-QueueJson (Join-Path $QueueDirectory 'launcher-status.json')
 $config=Read-QueueJson (Join-Path $QueueDirectory 'resolved-config.json')
 $queueAlive=Test-QueueProcess $status.pid $status.started_utc
 $childAlive=Test-QueueProcess $status.child_pid $status.updated_utc
 $launchAlive=Test-QueueProcess $launch.pid $launch.started_utc
 $stopping=Test-Path -LiteralPath $cancelPath
 $state=if($status){[string]$status.state}else{'starting'}
 $message=if($status){[string]$status.message}else{'Waiting for queue status...'}
 $terminal=$false
 $progress=$status.progress
 if($childAlive -and -not $queueAlive){
  $worker=Read-QueueJson (Find-WorkerProgress $status)
  if($worker){$progress=$worker}
  $state=if($stopping){'cancelling'}else{'worker_running'}
  $message='The queue monitor stopped, but its worker is still running. Its latest progress is shown below.'
 }elseif($queueAlive){
  if($stopping -and $state -ne 'complete'){$state='cancelling'}
 }elseif($launchAlive){
  $state='starting'
  $message='The queue process is starting.'
  $progress=$null
 }elseif($state -eq 'complete'){
  $terminal=$true
 }elseif($stopping -or $state -eq 'cancelled'){
  $state='cancelled'
  $message='The queue and its worker have stopped. Completed checkpoints are preserved.'
  $terminal=$true
 }elseif($status){
  if($state -ne 'error'){
   $state='interrupted'
   $message='The queue process has stopped. Reopen the Start shortcut to resume remaining tasks; a partial training run is preserved and requires a new queue.'
  }
  $terminal=$true
 }elseif($launch -or ([DateTime]::UtcNow-$opened).TotalSeconds -ge 15){
  $state='startup_failed'
  $message='No queue process is running. Check the startup error log and reopen the Start shortcut.'
  $terminal=$true
 }
 if(-not $Once){try{Clear-Host}catch{}}
 Write-Host 'APOLLO | OVERWATCH TRAINING QUEUE' -ForegroundColor Cyan
 if($config.sources){Write-Host ('{0} reviewed datasets -> one combined model' -f @($config.sources).Count)}
 else{Write-Host 'Reviewed datasets -> one combined model'}
 Write-Host ''
 Write-Host ('Status: '+$state) -ForegroundColor Yellow
 if($state -eq 'comparing'){Write-Host 'Comparing the new model with the previous model.'}
 else{Write-Host $message}
 if($status.state -eq 'waiting_downloads' -and $queueAlive){
  Write-Host ''
  foreach($source in $status.missing){Write-Host ('Download: '+$source.name);Write-Host ('  '+$source.url)}
  Write-Host 'Save ZIPs in Downloads. Completed downloads are checked automatically.'
 }
 if($progress){
  if($progress.epoch){
   $maximum=if($progress.epochs){$progress.epochs}elseif($config.epochs){$config.epochs}else{$null}
   $line='Epoch: '+$progress.epoch
   if($maximum){$line+=' / '+$maximum+' max'}
   if($progress.batches){$line+=(' | Batch: {0} / {1}' -f $progress.batch,$progress.batches)}
   Write-Host $line
  }
  if($progress.total){Write-Host ('{0}: {1} / {2} images' -f $progress.model,$progress.images,$progress.total)}
  if($progress.gpu){Write-Host ('GPU: '+$progress.gpu)}
  if($progress.eta_seconds){Write-Host ('Estimated training time left: '+[TimeSpan]::FromSeconds([int]$progress.eta_seconds).ToString())}
  if($progress.message){Write-Host $progress.message}
 }
 if($status.prepared){
  Write-Host ('New images retained: '+$status.prepared.new_images)
  Write-Host ('Existing images replayed once: '+$status.prepared.original_replay_images)}
 if($status.output){Write-Host '';Write-Host ('Output: '+$status.output)}
 if($status.checkpoint){Write-Host ('PyTorch model: '+$status.checkpoint)}
 if($status.log){Write-Host ('Detailed log: '+$status.log)}
 if($launch.stderr){Write-Host ('Queue error log: '+$launch.stderr)}
 Write-Host ''
 if($Once){break}
 if($terminal){
  Write-Host 'Press any key to close.'
  try{$null=$Host.UI.RawUI.ReadKey('NoEcho,IncludeKeyDown')}catch{}
  break
 }
 Write-Host 'Closing this window leaves any running queue/worker active.'
 Write-Host 'Press S to stop the queue and preserve completed checkpoints.'
 for($tick=0;$tick -lt 20;$tick++){
  $keyAvailable=$false
  try{$keyAvailable=[Console]::KeyAvailable}catch{}
  if($keyAvailable){
   $key=[Console]::ReadKey($true)
   if($key.Key -eq 'S'){
    Set-Content -LiteralPath $cancelPath -Value 'Stopped from progress window'
    Write-Host 'Stop requested; waiting for the current batch/check to finish.' -ForegroundColor Yellow
   }
  }
  Start-Sleep -Milliseconds 100
 }
}
