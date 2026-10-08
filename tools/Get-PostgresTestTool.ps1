[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
$root=Join-Path $repo '.tools\postgres-test'
$archive=Join-Path $root 'postgresql-17.11-1-windows-x64-binaries.zip'
$destination=Join-Path $root '17.11'
$expected='6eabdf00d2893713b75db4336a23c3fdf505f056e217ec6e2e95d901750cfea3'
$null=New-Item -ItemType Directory -Force -Path $root
if(!(Test-Path -LiteralPath $archive)){
    $priorProgress=$ProgressPreference
    try {
        $ProgressPreference='SilentlyContinue'
        Invoke-WebRequest -UseBasicParsing -Uri 'https://get.enterprisedb.com/postgresql/postgresql-17.11-1-windows-x64-binaries.zip' -OutFile $archive -TimeoutSec 600
    } finally {$ProgressPreference=$priorProgress}
}
if((Get-FileHash -LiteralPath $archive).Hash -ine $expected){throw 'Pinned official PostgreSQL archive checksum mismatch.'}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip=[IO.Compression.ZipFile]::OpenRead($archive)
try {
    foreach($entry in $zip.Entries){
        if($entry.FullName -notmatch '^pgsql/(bin|lib|share)/' -or !$entry.Name){continue}
        $path=[IO.Path]::GetFullPath((Join-Path $destination $entry.FullName))
        if(!$path.StartsWith($destination+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid archive member.'}
        for($part=$path;$part;$part=Split-Path -Parent $part){
            if((Test-Path -LiteralPath $part) -and ((Get-Item -LiteralPath $part -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Redirected test-tool path refused.'}
        }
        if(!(Test-Path -LiteralPath $path)){
            $null=New-Item -ItemType Directory -Force -Path (Split-Path $path -Parent)
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$path,$false)
        }
        $stream=$entry.Open();$sha=[Security.Cryptography.SHA256]::Create()
        try {$hash=[BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','')}
        finally {$stream.Dispose();$sha.Dispose()}
        if((Get-FileHash -LiteralPath $path).Hash -ine $hash){throw 'Cached PostgreSQL test tool differs from the pinned archive; not executed or overwritten.'}
    }
} finally {$zip.Dispose()}
Write-Output 'Pinned PostgreSQL 17.11 test binaries verified under ignored .tools. No database or Windows service created.'
