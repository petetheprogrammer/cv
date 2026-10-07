param([string]$Results='artifacts/verification/mail-setup')
$ErrorActionPreference='Stop'
. "$PSScriptRoot\AccountMailSetup.Common.ps1"
$root=Join-Path ([IO.Path]::GetTempPath()) ('apollo-mail-fixture-'+[guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $root
$config=Join-Path $root 'apollo-staging.json'; [IO.File]::WriteAllText($config,'inert fixture only')
$before=(Get-FileHash -LiteralPath $config).Hash; $count=0
function Check([bool]$ok,[string]$message){if(!$ok){throw $message};$script:count++}
function Reject([scriptblock]$work){$rejected=$false;try{& $work|Out-Null}catch{$rejected=$true};Check $rejected 'Unsafe mail input was accepted.'}
$fixture='re_inert_fixture_never_send_123456789'
$secure=ConvertTo-SecureString $fixture -AsPlainText -Force
try {
    $directory=Save-PendingMailCredential $root $secure
    $text=[IO.File]::ReadAllText((Join-Path $directory 'pending-mail.json'))
    $data=$text|ConvertFrom-Json
    Check (!$text.Contains($fixture)) 'Plaintext credential was stored.'
    $restored=ConvertTo-SecureString $data.apiKeyDpapi
    $credential=[PSCredential]::new('fixture',$restored)
    Check ($credential.GetNetworkCredential().Password -ceq $fixture) 'DPAPI roundtrip failed.'
    $restored.Dispose();$credential=$null
    Check ($data.enabled -eq $false -and $data.dailyLimit -eq 90) 'Pending settings must not activate mail.'
    $acl=Get-Acl -LiteralPath $directory
    Check $acl.AreAccessRulesProtected 'Private directory inherited broad access.'
    $allowed=@([Security.Principal.WindowsIdentity]::GetCurrent().User.Value,'S-1-5-18')
    $sids=@($acl.Access | ForEach-Object {$_.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value})
    Check (@($sids | Where-Object {$_ -notin $allowed}).Count -eq 0 -and $sids.Count -eq 2) 'Unexpected credential readers.'
    Check ((Get-FileHash -LiteralPath $config).Hash -ceq $before) 'Existing configuration changed.'
    $again=Save-PendingMailCredential $root $secure
    Check ($again -cne $directory -and [IO.File]::ReadAllText((Join-Path $directory 'pending-mail.json')) -ceq $text) 'Previous credential overwritten.'
    Reject {Save-PendingMailCredential 'relative-path' $secure}
    Reject {Save-PendingMailCredential '\\unreachable\share' $secure}
    Reject {Save-PendingMailCredential (Join-Path $root 'missing') $secure}
    $bad=ConvertTo-SecureString 'not_a_resend_key_123456789' -AsPlainText -Force
    Reject {Save-PendingMailCredential $root $bad};$bad.Dispose()
    $junction=Join-Path $root 'redirected';$null=New-Item -ItemType Junction -Path $junction -Target $directory
    Reject {Save-PendingMailCredential $junction $secure}
    $configFixture=@{Security=@{Issuer='https://localhost:7443/';LeaseKeyPath='inert-existing-key'};
        Kestrel=@{Endpoints=@{Https=@{Url='https://127.0.0.1:7443'}}};
        ConnectionStrings=@{Apollo='Host=127.0.0.1;Port=15432;Database=apollo_staging;Username=fixture;Password=fixture'};
        CustomPreserved=@{value=@(1,2,3)}}
    $enabled=(New-PrivateMailConfiguration ($configFixture|ConvertTo-Json -Depth 8) $data)|ConvertFrom-Json
    Check ($enabled.AccountMail.Enabled -and $enabled.AccountMail.ApiKey -ceq $fixture -and $enabled.AccountMail.DailyLimit -eq 90) 'Mail activation settings are incorrect.'
    Check ($enabled.Security.LeaseKeyPath -ceq 'inert-existing-key' -and ($enabled.CustomPreserved.value -join ',') -ceq '1,2,3') 'Existing settings were not preserved.'
    $configFixture.PublicHosting=@{Enabled=$true};Reject {New-PrivateMailConfiguration ($configFixture|ConvertTo-Json -Depth 8) $data};$configFixture.Remove('PublicHosting')
    $configFixture.Kestrel.Endpoints.Extra=@{Url='https://127.0.0.1:7444'};Reject {New-PrivateMailConfiguration ($configFixture|ConvertTo-Json -Depth 8) $data};$configFixture.Kestrel.Endpoints.Remove('Extra')
    $configFixture.ConnectionStrings.Apollo='Host=remote.invalid;Database=fixture';Reject {New-PrivateMailConfiguration ($configFixture|ConvertTo-Json -Depth 8) $data}
    $configFixture.ConnectionStrings.Apollo='Host=127.0.0.1;Port=15432;Database=apollo_staging';$configFixture.AccountMail=@{Enabled=$true};Reject {New-PrivateMailConfiguration ($configFixture|ConvertTo-Json -Depth 8) $data}
    # Exercise the actual .NET atomic replacement on Windows PowerShell 5.1,
    # including restoration of original bytes and preservation of private ACLs.
    $protectedConfig=Join-Path $directory 'apollo-staging.json'
    [IO.File]::WriteAllText($protectedConfig,'original inert settings')
    $originalAcl=(Get-Acl -LiteralPath $protectedConfig).Sddl
    Set-PrivateMailConfigurationFile $protectedConfig 'updated inert settings'
    Check ([IO.File]::ReadAllText($protectedConfig) -ceq 'updated inert settings') 'Atomic configuration replacement failed.'
    Check ((Get-Acl -LiteralPath $protectedConfig).Sddl -ceq $originalAcl) 'Replacement changed the private ACL.'
    Check (@(Get-ChildItem -LiteralPath $directory -Filter 'mail-config-*.tmp').Count -eq 0) 'Replacement left temporary configuration files.'
    Set-PrivateMailConfigurationFile $protectedConfig 'original inert settings'
    Check ([IO.File]::ReadAllText($protectedConfig) -ceq 'original inert settings' -and (Get-Acl -LiteralPath $protectedConfig).Sddl -ceq $originalAcl) 'Recovery did not restore bytes and ACL.'
    $locked=[IO.File]::Open($protectedConfig,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::None)
    try {Reject {Set-PrivateMailConfigurationFile $protectedConfig 'must not replace locked file'}} finally {$locked.Dispose()}
    Check ([IO.File]::ReadAllText($protectedConfig) -ceq 'original inert settings' -and @(Get-ChildItem -LiteralPath $directory -Filter 'mail-config-*.tmp').Count -eq 0) 'Failed replacement changed the target or left a temporary file.'
    $null=New-Item -ItemType Directory -Path $Results -Force
    [IO.File]::WriteAllText((Join-Path ([IO.Path]::GetFullPath($Results)) 'summary.json'),(@{passed=$count;failed=0;skipped=0;inertFixturesOnly=$true;networkRequests=0;servicesChanged=0}|ConvertTo-Json))
    Write-Output "Mail credential staging: $count passed; no network, real credential or live service access."
} finally {$secure.Dispose();$fixture=$null;$data=$null;$text=$null}
exit 0
