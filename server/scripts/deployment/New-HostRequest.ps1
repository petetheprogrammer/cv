# Workflow input is data, never evaluated as shell code.
. "$PSScriptRoot/HostOperations.Common.ps1"
if ($env:GITHUB_REF -cne 'refs/heads/main' -or $env:GITHUB_ACTOR -ine $env:GITHUB_REPOSITORY_OWNER -or $env:GITHUB_TRIGGERING_ACTOR -ine $env:GITHUB_REPOSITORY_OWNER) { throw 'Owner approval on main is required.' }
if (!$env:HOST_REQUEST -or $env:HOST_REQUEST.Length -gt 60000) { throw 'Invalid request size.' }
$request=$env:HOST_REQUEST | ConvertFrom-Json
$request | Add-Member -MemberType NoteProperty -Name approvalRun -Value $env:GITHUB_RUN_ID -Force
Assert-HostOperation $request
if ($request.action -in @('deploy','register')) {
    $main=Invoke-DeploymentApi $env:GITHUB_REPOSITORY 'branches/main' $env:GH_TOKEN
    if ($main.commit.sha -cne $request.commit -or $env:GITHUB_SHA -cne $request.commit) { throw 'Approval must target the current main commit.' }
    $run=Invoke-DeploymentApi $env:GITHUB_REPOSITORY "actions/runs/$($request.verificationRun)" $env:GH_TOKEN
    $jobs=Invoke-DeploymentApi $env:GITHUB_REPOSITORY "actions/runs/$($request.verificationRun)/jobs?per_page=100" $env:GH_TOKEN
    Assert-HostVerification $run $jobs.jobs ([pscustomobject]@{repository=$env:GITHUB_REPOSITORY}) $request.commit
}
$null=New-Item -ItemType Directory -Path approved
Write-DeploymentJson "$PWD/approved/request.json" $request
if ($request.action -in @('deploy','register')) {
    $artifacts=Invoke-DeploymentApi $env:GITHUB_REPOSITORY "actions/runs/$($request.verificationRun)/artifacts?per_page=100" $env:GH_TOKEN
    $match=@($artifacts.artifacts | Where-Object name -CEQ "backend-$($request.commit)")
    if ($match.Count -ne 1) { throw 'Tested backend artifact is unavailable.' }
    Save-DeploymentArtifact $env:GITHUB_REPOSITORY $match[0] $env:GH_TOKEN "$PWD/backend.zip"
    Expand-DeploymentArchive "$PWD/backend.zip" "$PWD/tested"
    $archive="$PWD/tested/server-$($request.commit).zip"
    $manifestPath="$PWD/tested/server-$($request.commit).json"
    $manifest=Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    if ($manifest.commit -cne $request.commit -or (Get-FileHash -LiteralPath $archive).Hash.ToLowerInvariant() -cne $manifest.archiveSha256) { throw 'Artifact identity mismatch.' }
    Expand-DeploymentArchive $archive "$PWD/unpacked"
    Assert-BackendPackage "$PWD/unpacked/server-$($request.commit)" $manifest $request.commit
    Copy-Item -LiteralPath $archive,$manifestPath -Destination "$PWD/approved"
}
