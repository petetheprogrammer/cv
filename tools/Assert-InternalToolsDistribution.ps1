param([Parameter(Mandatory=$true)][string]$BundleRoot)
$ErrorActionPreference = 'Stop'
$policy = Get-Content -Raw -LiteralPath (Join-Path $BundleRoot 'distribution-policy.json') | ConvertFrom-Json
if ($policy.internalTools -isnot [bool] -or $policy.internalTools -ne $false) { throw 'Customer bundle must explicitly disable internal tools.' }
if ($policy.networkTiming -isnot [bool] -or !$policy.networkTiming) { throw 'Customer bundle must explicitly include the reviewed NetX UI.' }
foreach ($entry in @('aim', 'annotation', 'network_probe.exe')) {
    if (Test-Path -LiteralPath (Join-Path $BundleRoot $entry)) { throw 'Customer bundle contains internal tools; use a clean installation.' }
}
Write-Output 'Dataset Studio helpers and developer probe CLI excluded; reviewed NetX UI included.'
