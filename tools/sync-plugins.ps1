param([Parameter(Mandatory=$true)][string]$Destination)
$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$targetDirectory = [IO.Path]::GetFullPath((Join-Path $repoRoot $Destination))
$allowedTargets = @([IO.Path]::GetFullPath((Join-Path $repoRoot 'build/plugins')), [IO.Path]::GetFullPath((Join-Path $repoRoot 'dist/Apollo/plugins')))
if ($targetDirectory -notin $allowedTargets) { throw "Refusing to replace a directory outside Apollo's generated plugin destinations." }
if (Test-Path -LiteralPath $targetDirectory) { Remove-Item -LiteralPath $targetDirectory -Recurse -Force }
Copy-Item -LiteralPath (Join-Path $repoRoot 'plugins') -Destination $targetDirectory -Recurse
