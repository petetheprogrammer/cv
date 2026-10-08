[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$AgeDirectory,[string]$Results='artifacts/https-manual-keys/encrypted-backup')
$ErrorActionPreference='Stop'
$age=(Resolve-Path -LiteralPath (Join-Path $AgeDirectory 'age.exe')).Path
$keygen=(Resolve-Path -LiteralPath (Join-Path $AgeDirectory 'age-keygen.exe')).Path
$hash=(Get-FileHash -LiteralPath $age).Hash
$root=Join-Path ([IO.Path]::GetTempPath()) ('apollo-encrypted-fixture-'+[guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $root
$source=Join-Path $root 'source';$null=New-Item -ItemType Directory -Path $source
$count=0
function Check([bool]$value,[string]$why){if(!$value){throw $why};$script:count++}
function Refused([scriptblock]$operation){$rejected=$false;try{& $operation}catch{$rejected=$true};Check $rejected 'Unsafe export was not rejected.'}
foreach($name in @('database.dump','before.snapshot','apollo-staging.json','sign.pfx','encrypt.pfx','https.pfx','lease.pem','https-public.pem','https-public.cer','postgres-admin.dpapi')){[IO.File]::WriteAllText((Join-Path $source $name),'inert fixture: '+$name)}
foreach($name in @('cookie-keys','packages')){$null=New-Item -ItemType Directory -Path (Join-Path $source $name);[IO.File]::WriteAllText((Join-Path $source ($name+'\fixture')),'inert fixture')}
[IO.File]::WriteAllText((Join-Path $source 'must-not-export.log'),'excluded development log')
[IO.File]::WriteAllText((Join-Path $source 'verification.json'),(@{restoreVerified=$true;candidateMigrationsVerified=$true;rollbackReadinessVerified=$true;databaseDumpSha256=(Get-FileHash (Join-Path $source 'database.dump')).Hash}|ConvertTo-Json))
$identity=Join-Path $root 'fixture-identity.txt'
$keygenInfo=New-Object Diagnostics.ProcessStartInfo;$keygenInfo.FileName=$keygen;$keygenInfo.Arguments='-o "'+$identity+'"';$keygenInfo.UseShellExecute=$false;$keygenInfo.CreateNoWindow=$true;$keygenInfo.RedirectStandardError=$true
$keygenProcess=[Diagnostics.Process]::Start($keygenInfo);$null=$keygenProcess.StandardError.ReadToEnd();$keygenProcess.WaitForExit();Check ($keygenProcess.ExitCode -eq 0) 'Fixture key generation failed.';$keygenProcess.Dispose()
$recipient=(& $keygen -y $identity).Trim()
$output=Join-Path $root 'fixture.tar.age'
& "$PSScriptRoot\Export-EncryptedBackup.ps1" -VerifiedBackup $source -Recipient $recipient -AgeExecutable $age -AgeSha256 $hash -OutputFile $output
Check (Test-Path -LiteralPath $output) 'Encrypted export missing.'
$zipPath=Join-Path $root 'decrypted-fixture.tar'
& $age -d -i $identity -o $zipPath $output
Check ($LASTEXITCODE -eq 0) 'Isolated fixture decryption failed.'
$entries=@(& "$env:SystemRoot\System32\tar.exe" -tf $zipPath)
Check ($LASTEXITCODE -eq 0 -and $entries.Count -eq 13) 'Unexpected archive allowlist.'
Check ($entries -notcontains 'must-not-export.log') 'Excluded log leaked into backup.'
$fixture=& "$env:SystemRoot\System32\tar.exe" -xOf $zipPath database.dump
Check ($LASTEXITCODE -eq 0 -and $fixture -ceq 'inert fixture: database.dump') 'Roundtrip bytes changed.'
# Match the hosted runner's BOM-bearing console input encoding. The binary pipe
# must not emit text preambles into either the NUL list or the plaintext tar.
$priorEncoding=[Console]::InputEncoding
$encodings=@((New-Object Text.UTF8Encoding($true)),[Text.Encoding]::Unicode)
try {
    foreach($encoding in $encodings){
        [Console]::InputEncoding=$encoding
        $encodedOutput=Join-Path $root ($encoding.WebName+'.tar.age')
        & "$PSScriptRoot\Export-EncryptedBackup.ps1" -VerifiedBackup $source -Recipient $recipient -AgeExecutable $age -AgeSha256 $hash -OutputFile $encodedOutput
        $encodedTar=Join-Path $root ($encoding.WebName+'.tar')
        & $age -d -i $identity -o $encodedTar $encodedOutput
        Check ($LASTEXITCODE -eq 0) 'BOM-console export did not decrypt.'
        $encodedEntries=@(& "$env:SystemRoot\System32\tar.exe" -tf $encodedTar)
        Check ($LASTEXITCODE -eq 0 -and ($entries -join "`n") -ceq ($encodedEntries -join "`n")) 'Console encoding changed the allowlisted archive members.'
        Check (((Get-Item -LiteralPath $encodedTar).Length % 512) -eq 0) 'Text preamble appended to binary tar stream.'
        $encodedFixture=& "$env:SystemRoot\System32\tar.exe" -xOf $encodedTar database.dump
        Check ($LASTEXITCODE -eq 0 -and $encodedFixture -ceq 'inert fixture: database.dump') 'BOM-console roundtrip bytes changed.'
    }
} finally { [Console]::InputEncoding=$priorEncoding }
Add-Type -TypeDefinition @'
using System.Text;
using System.Runtime.InteropServices;
public static class ApolloBackupFixturePaths {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    public static extern uint GetShortPathName(string path, StringBuilder value, uint capacity);
}
'@
$shortBuffer=New-Object Text.StringBuilder 32768
$shortLength=[ApolloBackupFixturePaths]::GetShortPathName($source,$shortBuffer,32768)
$aliasVerified=$false;$skipped=0
if($shortLength -gt 0 -and $shortBuffer.ToString() -cne $source){
    $aliasOutput=Join-Path $root 'short-alias.tar.age'
    & "$PSScriptRoot\Export-EncryptedBackup.ps1" -VerifiedBackup $shortBuffer.ToString() -Recipient $recipient -AgeExecutable $age -AgeSha256 $hash -OutputFile $aliasOutput
    $aliasTar=Join-Path $root 'alias.tar'; & $age -d -i $identity -o $aliasTar $aliasOutput
    Check ($LASTEXITCODE -eq 0) 'Short-path export did not decrypt.'
    $aliasEntries=@(& "$env:SystemRoot\System32\tar.exe" -tf $aliasTar)
    Check (($entries -join "`n") -ceq ($aliasEntries -join "`n")) 'Short/full paths produced different archive members.'
    $aliasVerified=$true
}else{$skipped=1;Write-Output 'SKIP: This filesystem did not provide a distinct Windows short-path alias.'}
Refused {& "$PSScriptRoot\Export-EncryptedBackup.ps1" -VerifiedBackup $source -Recipient $recipient -AgeExecutable $age -AgeSha256 $hash -OutputFile $output}
Refused {& "$PSScriptRoot\Export-EncryptedBackup.ps1" -VerifiedBackup $source -Recipient 'not-a-public-recipient' -AgeExecutable $age -AgeSha256 $hash -OutputFile (Join-Path $root 'invalid.age')}
Refused {& "$PSScriptRoot\Export-EncryptedBackup.ps1" -VerifiedBackup $source -Recipient $recipient -AgeExecutable $age -AgeSha256 ('0'*64) -OutputFile (Join-Path $root 'wrong-tool.age')}
[IO.File]::AppendAllText((Join-Path $source 'database.dump'),'changed')
Refused {& "$PSScriptRoot\Export-EncryptedBackup.ps1" -VerifiedBackup $source -Recipient $recipient -AgeExecutable $age -AgeSha256 $hash -OutputFile (Join-Path $root 'changed.age')}
[IO.File]::WriteAllText((Join-Path $source 'database.dump'),'inert fixture: database.dump')
$outside=Join-Path $root 'outside';$null=New-Item -ItemType Directory -Path $outside
[IO.File]::WriteAllText((Join-Path $outside 'outside-fixture'),'must not traverse')
$null=New-Item -ItemType Junction -Path (Join-Path $source 'packages\redirected') -Target $outside
Refused {& "$PSScriptRoot\Export-EncryptedBackup.ps1" -VerifiedBackup $source -Recipient $recipient -AgeExecutable $age -AgeSha256 $hash -OutputFile (Join-Path $root 'redirected.age')}
$null=New-Item -ItemType Directory -Force -Path $Results
[IO.File]::WriteAllText((Join-Path ([IO.Path]::GetFullPath($Results)) 'summary.json'),(@{passed=$count;failed=0;skipped=$skipped;shortAliasVerified=$aliasVerified;inertFixturesOnly=$true;offPcRecoveryVerified=$false}|ConvertTo-Json))
Write-Output "Encrypted backup fixtures: $count passed; no real backup or external transfer performed."
