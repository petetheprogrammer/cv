# Inputs arrive as environment variables, never interpolated into shell code.
. "$PSScriptRoot/Deployment.Common.ps1"
if ($env:GITHUB_REF -cne 'refs/heads/main' -or $env:GITHUB_ACTOR -ine $env:GITHUB_REPOSITORY_OWNER -or $env:GITHUB_TRIGGERING_ACTOR -ine $env:GITHUB_REPOSITORY_OWNER) { throw 'Only the repository owner may approve on main.' }
$request = [ordered]@{schema=1;action=$env:DEPLOY_ACTION;approvalRun=$env:GITHUB_RUN_ID}
if ($env:DEPLOY_ACTION -eq 'deploy') {
    $request.commit=$env:DEPLOY_COMMIT; $request.verificationRun=$env:DEPLOY_VERIFICATION
    $request.timing=$env:DEPLOY_TIMING; $request.notBefore=$env:DEPLOY_NOT_BEFORE
    $request.windowStart=$env:DEPLOY_START; $request.windowEnd=$env:DEPLOY_END
    $request.timeZone=$env:DEPLOY_ZONE; $request.days=@($env:DEPLOY_DAYS.Split(',') | ForEach-Object {$_.Trim()})
}
Assert-DeploymentRequest ([pscustomobject]$request)
if ($request.action -eq 'deploy') {
    $main = Invoke-DeploymentApi $env:GITHUB_REPOSITORY 'branches/main' $env:GH_TOKEN
    if ($main.commit.sha -cne $request.commit -or $env:GITHUB_SHA -cne $request.commit) { throw 'Approval must target the current main commit running this workflow.' }
    $run = Invoke-DeploymentApi $env:GITHUB_REPOSITORY "actions/runs/$($request.verificationRun)" $env:GH_TOKEN
    $jobs = Invoke-DeploymentApi $env:GITHUB_REPOSITORY "actions/runs/$($request.verificationRun)/jobs?per_page=100" $env:GH_TOKEN
    Assert-VerificationRun $run $jobs.jobs $env:GITHUB_REPOSITORY $request.commit
}
$null = New-Item -ItemType Directory -Path approved
Write-DeploymentJson "$PWD/approved/request.json" $request
