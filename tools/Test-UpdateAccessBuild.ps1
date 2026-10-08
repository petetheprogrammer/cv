param([Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$root = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $root) { throw 'Choose a new build-boundary evidence directory.' }
& "$repo/tools/prepare-update-access.ps1"
New-Item -ItemType Directory -Path $root | Out-Null
$cmake = "$repo/.tools/bootstrap/Scripts/cmake.exe"
$env:PATH = "$repo/.tools/bootstrap/Scripts;$env:PATH"
Push-Location $repo
try {
    $cases = @(
        @{name='stable-rejected';channel='stable';team='test-team';aud=('a'*64);valid=$false},
        @{name='partial-rejected';channel='staging';team='test-team';aud='';valid=$false},
        @{name='private-staging';channel='staging';team='test-team';aud=('a'*64);valid=$true}
    )
    foreach ($case in $cases) {
        $destination = "$root/$($case.name)"
        # Windows PowerShell turns redirected native stderr into ErrorRecords.
        # Capture the deliberate failure, then assert its exit code AND message.
        $priorErrors = $ErrorActionPreference
        try {
            $ErrorActionPreference = 'Continue'
            $output = & $cmake --preset windows-local -B $destination "-DAPOLLO_UPDATE_CHANNEL=$($case.channel)" "-DAPOLLO_UPDATE_ACCESS_TEAM=$($case.team)" "-DAPOLLO_UPDATE_ACCESS_AUD=$($case.aud)" 2>&1
            $code = $LASTEXITCODE
        } finally { $ErrorActionPreference = $priorErrors }
        [IO.File]::WriteAllText("$root/$($case.name).txt", ($output -join "`n"))
        if ($case.valid) {
            if ($code -ne 0) { throw 'Valid private staging build configuration failed.' }
            $receipt = Get-Content -Raw -LiteralPath "$destination/update-config.json" | ConvertFrom-Json
            if ($receipt.channel -ne 'staging' -or $receipt.accessTeam -ne $case.team -or $receipt.accessAudience -ne $case.aud -or
                (Get-FileHash -LiteralPath "$destination/cloudflared-access.exe").Hash.ToLowerInvariant() -ne 'f096265ec2fcbe9bb6e2d64268db167ced3fcbb83d894bdb9e2fcdb26f2ea7e2') { throw 'Private helper/build receipt mismatch.' }
        } elseif ($code -eq 0 -or ($output -join "`n") -notmatch 'Cloudflare Access is explicitly private staging only') { throw 'Invalid Access build did not fail at its expected boundary.' }
    }
    [IO.File]::WriteAllText("$root/summary.json", '{"passed":3,"failed":0,"skipped":0}')
    Write-Output '3 private update build-boundary cases passed. No application installation or authentication performed.'
} finally { Pop-Location }
