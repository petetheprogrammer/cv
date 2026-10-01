param(
 [Parameter(Mandatory=$true)][string]$OutputPath,
 [Parameter(Mandatory=$true)][string]$LogPath,
 [string]$ErrorLogPath=''
)
$ErrorActionPreference='Stop'
$Host.UI.RawUI.WindowTitle='Apollo - Model Refinement - 100 Epochs'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$previous=''
while($true) {
 $lines=@('Apollo model refinement - live training progress',
          'Closing this window does not stop training.',
          ('Output: '+$OutputPath),'')
 $statusPath=Join-Path $OutputPath 'status.json'
 if(Test-Path -LiteralPath $statusPath){
  try {
   $s=Get-Content -LiteralPath $statusPath -Raw -Encoding UTF8|ConvertFrom-Json
   $lines+=('State: '+$s.state)
   if($s.epoch){$lines+=('Completed epochs: '+$s.epoch+' / '+$s.epochs)}
   if($s.elapsed_seconds){$lines+=('Elapsed: '+[TimeSpan]::FromSeconds([math]::Round($s.elapsed_seconds)).ToString())}
  }catch{}
 }else{$lines+='Preparing the combined dataset / waiting for training to start...'}
 $lines+=''
 if(Test-Path -LiteralPath $LogPath){$lines+=@(Get-Content -LiteralPath $LogPath -Encoding UTF8 -Tail 9)}
 if($ErrorLogPath -and (Test-Path -LiteralPath $ErrorLogPath) -and (Get-Item -LiteralPath $ErrorLogPath).Length){
  $lines+='';$lines+=@(Get-Content -LiteralPath $ErrorLogPath -Encoding UTF8 -Tail 3)
 }
 $text=($lines -join "`n") -replace '\x1b\[[0-?]*[ -/]*[@-~]',''
 if($text -ne $previous){Clear-Host;Write-Host $text;$previous=$text}
 if(Test-Path -LiteralPath ($OutputPath+'-process.json')){
  $result=Get-Content -LiteralPath ($OutputPath+'-process.json') -Raw|ConvertFrom-Json
  Write-Host ("`nTraining process finished. Exit code: "+$result.exitCode)
  break
 }
 Start-Sleep -Seconds 1
}
