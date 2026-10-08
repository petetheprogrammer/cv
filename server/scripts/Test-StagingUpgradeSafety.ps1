param([string]$OutputDirectory='artifacts/staging-upgrade-safety')
$ErrorActionPreference='Stop'
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if(Test-Path -LiteralPath $output){throw 'Use a new fixture directory.'}
New-Item -ItemType Directory -Path $output | Out-Null
$results=@()
function Reject([string]$Name,[string]$Script,[string[]]$Arguments){
    $message=& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot $Script) @Arguments
    if($LASTEXITCODE -eq 0){throw ('Unexpected success: '+$Name)}
    if(($message -join '') -match 'fixture-override-secret'){throw 'Configuration override leaked.'}
    $script:results+=@{name=$Name;passed=$true}
    Write-Output ('PASS: '+$Name)
}
# Must fail before path/service/database access; these are not real deployments.
Reject 'Missing candidate cannot start a backup' 'Backup-VerifyStaging.ps1' @('-Root',$output,'-CandidateDirectory',(Join-Path $output 'missing'))
Reject 'Missing release/receipt cannot change a service' 'Upgrade-StagingService.ps1' @('-Root',$output,'-CandidateDirectory',(Join-Path $output 'missing'),'-VerifiedBackup',(Join-Path $output 'absent'),'-CheckOnly')
$before=$env:ConnectionStrings__Apollo
try {
    $env:ConnectionStrings__Apollo='fixture-override-secret'
    Reject 'Backup rejects inherited database overrides without disclosure' 'Backup-VerifyStaging.ps1' @('-Root',$output,'-CandidateDirectory',$output)
    Reject 'Upgrade rejects inherited database overrides without disclosure' 'Upgrade-StagingService.ps1' @('-Root',$output,'-CandidateDirectory',$output,'-VerifiedBackup',$output,'-CheckOnly')
} finally {$env:ConnectionStrings__Apollo=$before}
[IO.File]::WriteAllText((Join-Path $output 'results.json'),(@{passed=$results.Count;failed=0;skipped=0;tests=$results} | ConvertTo-Json -Depth 5))
Write-Output ("{0} passed; 0 failed; 0 skipped. No real deployment or service modified." -f $results.Count)
# All negative-case exit codes were asserted above; the suite itself succeeded.
exit 0
