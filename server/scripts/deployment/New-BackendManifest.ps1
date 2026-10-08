[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Commit, [Parameter(Mandatory=$true)][string]$Directory, [Parameter(Mandatory=$true)][string]$Archive, [Parameter(Mandatory=$true)][string]$Output)
. "$PSScriptRoot/Deployment.Common.ps1"
if ($Commit -cnotmatch '^[a-f0-9]{40}$') { throw 'A full source commit is required.' }
$root = (Resolve-Path -LiteralPath $Directory).Path.TrimEnd('\','/')
$migrationRoot = Join-Path $PSScriptRoot '../../Apollo.Server/Data/Migrations'
$migrations = @(Get-ChildItem -LiteralPath $migrationRoot -Filter '*.Designer.cs' | ForEach-Object {
    $content = [IO.File]::ReadAllText($_.FullName)
    if ($content -notmatch '\[Migration\("([A-Za-z0-9_]+)"\)\]') { throw 'Unrecognized migration declaration.' }
    $Matches[1]
} | Sort-Object)
$files = @(Get-ChildItem -LiteralPath $root -Recurse -File | Sort-Object FullName | ForEach-Object {
    @{ path=$_.FullName.Substring($root.Length + 1).Replace('\','/'); sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant() }
})
$manifest = @{schema=1;commit=$Commit;runtime='win-x64';selfContained=$true;migrations=$migrations;files=$files;archiveSha256=(Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant()}
Write-DeploymentJson $Output $manifest
