$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DiscordSetup.Common.ps1')
$script:checks = 0
function Check([bool]$ok, [string]$label) { if (!$ok) { throw "FAIL: $label" }; $script:checks++ }
function Reject([scriptblock]$run, [string]$label) { $failed=$false; try { & $run | Out-Null } catch { $failed=$true }; Check $failed $label }
foreach ($file in (Get-ChildItem -LiteralPath $PSScriptRoot -Filter '*.ps1')) {
    $tokens=$null; $errors=$null
    [System.Management.Automation.Language.Parser]::ParseFile($file.FullName,[ref]$tokens,[ref]$errors) | Out-Null
    Check ($errors.Count -eq 0) ('AST ' + $file.Name)
}
$application='100000000000000001'; $guild='100000000000000002'; $role='100000000000000003'
foreach ($bad in @('', '../role', '999999999999999999999', '00000000000000001')) { Reject { Assert-DiscordId $bad } 'Invalid ID rejected' }
Reject { Get-DiscordChannelPlan $guild $guild } '@everyone cannot be subscriber'
$plan = @(Get-DiscordChannelPlan $guild $role)
Check ($plan.Count -eq 11) '11 channels/categories'
foreach ($entry in @($plan | Where-Object { $_.name -eq 'MEMBERS' -or $_.parent -eq 'MEMBERS' })) {
    $everyone = @($entry.permission_overwrites | Where-Object { $_.id -eq $guild })[0]
    $subscriber = @($entry.permission_overwrites | Where-Object { $_.id -eq $role })[0]
    Check (([UInt64]$everyone.deny -band 1024) -ne 0 -and ([UInt64]$everyone.allow -band 1024) -eq 0) ('Private ' + $entry.name)
    Check (([UInt64]$subscriber.allow -band 1024) -ne 0) ('Subscriber access ' + $entry.name)
}
$announcement = @($plan | Where-Object { $_.name -eq 'announcements' })[0]
$permission = @($announcement.permission_overwrites | Where-Object { $_.id -eq $role })[0]
Check (([UInt64]$permission.deny -band 2048) -ne 0 -and ([UInt64]$permission.allow -band 2048) -eq 0) 'Announcements read-only'

$botRole = @{id='100000000000000004';name='Subscriber bot';permissions='268435472';managed=$true;tags=@{bot_id=$application}}
$state = @{Roles=@($botRole);Channels=@();Writes=0;Next=100000000000000020L;WrongApp=$false;WrongGuild=$false;GuildName='SleetVision';SingleArray=$false;ConfirmedName=$null;ConfirmedId=$null}
$fake = {
    param($method,$path,$body)
    $application='100000000000000001'; $guild='100000000000000002'; $role='100000000000000003'
    if ($method -eq 'GET') {
        switch ($path) {
            'oauth2/applications/@me' { return @{id=$(if ($state.WrongApp) {'100000000000000099'} else {$application})} }
            "guilds/$guild" { return @{id=$(if ($state.WrongGuild) {'100000000000000099'} else {$guild});name=$state.GuildName} }
            "guilds/$guild/roles" { if ($state.SingleArray) { return ,$state.Roles }; return $state.Roles }
            "guilds/$guild/channels" { if ($state.SingleArray) { return ,$state.Channels }; return $state.Channels }
            default { throw 'Unexpected route' }
        }
    }
    if ($method -ne 'POST') { throw 'No overwrite/delete requests allowed' }
    $state.Writes++
    if ($path -eq "guilds/$guild/roles") {
        $item=@{id=$role;name=$body.name;permissions=$body.permissions;managed=$false}; $state.Roles+=,$item; return $item
    }
    if ($path -eq "guilds/$guild/channels") {
        $state.Next++
        $item=@{id=[string]$state.Next;name=$body.name;type=$body.type;parent_id=$body['parent_id'];permission_overwrites=$body.permission_overwrites}
        $state.Channels+=,$item; return $item
    }
    throw 'Unexpected write'
}
$confirm={ $true }
Reject { Initialize-DiscordChannels $application $guild $fake { $false } } 'Cancellation'
Check ($state.Writes -eq 0) 'Cancellation has no side effects'
$state.WrongApp=$true
Reject { Initialize-DiscordChannels $application $guild $fake $confirm } 'Wrong bot application'
$state.WrongApp=$false; $state.WrongGuild=$true
Reject { Initialize-DiscordChannels $application $guild $fake $confirm } 'Wrong target guild'
Check ($state.Writes -eq 0) 'Wrong server ID has no side effects even with matching name'
$state.WrongGuild=$false
$first=Initialize-DiscordChannels $application $guild $fake $confirm
Check ($first.CreatedChannels -eq 11 -and $state.Writes -eq 12) 'Creates role and bounded plan'
$second=Initialize-DiscordChannels $application $guild $fake $confirm
Check ($second.ReusedChannels -eq 11 -and $state.Writes -eq 12) 'Idempotent rerun without mutations'
foreach ($name in @('Sleetvision', 'Sleet Vision Community')) {
    $state.GuildName = $name
    $renamed = Initialize-DiscordChannels $application $guild $fake {
        param($confirmedName, $confirmedId)
        $state.ConfirmedName = $confirmedName
        $state.ConfirmedId = $confirmedId
        return $true
    }
    Check ($renamed.ReusedChannels -eq 11 -and $state.Writes -eq 12) 'Renamed server accepted by verified ID without duplicate writes'
    Check ($state.ConfirmedName -ceq $name -and $state.ConfirmedId -ceq $guild) 'Actual name and exact ID sent to confirmation'
}
$state.Roles += @{id=$guild;name='@everyone';permissions='104324673';managed=$false}
$state.SingleArray = $true
$arrayResult = Initialize-DiscordChannels $application $guild $fake $confirm
Check ($arrayResult.ReusedChannels -eq 11 -and $state.Writes -eq 12) 'Non-enumerated REST arrays reuse only the exact role and channels'
$state.Channels[1].permission_overwrites=@()
Reject { Initialize-DiscordChannels $application $guild $fake $confirm } 'Mismatching existing permissions rejected'
Check ($state.Writes -eq 12) 'Existing permissions never overwritten'
$state.Roles[1].permissions='8'
Reject { Initialize-DiscordChannels $application $guild $fake $confirm } 'Privileged existing role rejected'
$state.Roles = @($state.Roles | Where-Object { $_.name -ne 'Subscriber' })
$publicChannel = @{id='100000000000000010';name='general';type=0;parent_id=$null;permission_overwrites=@()}
$state.Channels = @($publicChannel)
$state.Writes = 0
$freshArray = Initialize-DiscordChannels $application $guild $fake $confirm
Check ($freshArray.CreatedChannels -eq 11 -and $state.Writes -eq 12) 'First setup with REST arrays and pre-existing public channel'
Check ($state.Channels[0] -eq $publicChannel -and $publicChannel.permission_overwrites.Count -eq 0 -and !$publicChannel.parent_id) 'Existing public channel unchanged'
$repeatedArray = Initialize-DiscordChannels $application $guild $fake $confirm
Check ($repeatedArray.ReusedChannels -eq 11 -and $state.Writes -eq 12) 'Realistic collection rerun does not duplicate channels'
$permissionRoles = @(
    @{id=$guild;permissions='0';name='SYNTHETIC_PRIVATE_LABEL'},
    @{id='100000000000000004';permissions='268435472';tags=@{bot_id=$application};name='SYNTHETIC_PRIVATE_LABEL'}
)
$permissionReport = Get-DiscordSetupPermissionReport $permissionRoles $application $guild
Check $permissionReport.DefaultRolesIdentified 'Managed bot and everyone roles identified without names'
Check ($permissionReport.MissingFromDefaultRoles -contains 'CreatePrivateThreads') 'Missing overwrite permission is diagnosed'
Check ($permissionReport.MissingFromDefaultRoles -notcontains 'ManageChannels') 'Present channel management permission is not reported missing'
Check (!($permissionReport | ConvertTo-Json -Compress).Contains('SYNTHETIC_PRIVATE_LABEL')) 'Permission diagnostics exclude arbitrary labels'
$jsonRoles = $permissionRoles | ConvertTo-Json -Depth 4 | ConvertFrom-Json
Check ((Get-DiscordSetupPermissionReport $jsonRoles $application $guild).DefaultRolesIdentified) 'Real JSON role objects supported'
$permissionRoles[1].permissions='8'
Check ((Get-DiscordSetupPermissionReport $permissionRoles $application $guild).MissingFromDefaultRoles.Count -eq 0) 'Administrator permission is recognized, not recommended or granted'
Check (!(Get-DiscordSetupPermissionReport @() $application $guild).DefaultRolesIdentified) 'Unavailable roles reported unknown'
$permissionRoles[1].permissions='not-permissions'
Check (!(Get-DiscordSetupPermissionReport $permissionRoles $application $guild).DefaultRolesIdentified) 'Invalid permission values reported unknown'
$botPlan = @(Get-DiscordChannelPlan $guild $role $application)
foreach ($entry in @($botPlan | Where-Object { $_.name -eq 'MEMBERS' -or $_.parent -eq 'MEMBERS' })) {
    $botAccess = @($entry.permission_overwrites | Where-Object { $_.id -eq $application })
    Check ($botAccess.Count -eq 1 -and $botAccess[0].type -eq 1 -and $botAccess[0].allow -eq '1024' -and $botAccess[0].deny -eq '0') ('Bot view-only overwrite ' + $entry.name)
    $everyoneAccess = @($entry.permission_overwrites | Where-Object { $_.id -eq $guild })[0]
    Check ($everyoneAccess.allow -eq '0' -and $everyoneAccess.deny -eq '1024') ('Bot access does not open private channel ' + $entry.name)
}
Reject { Get-DiscordChannelPlan $guild $role $guild } 'Bot cannot be everyone'
$state.Roles = @($state.Roles | Where-Object { $_.id -ne $botRole.id })
Reject { Initialize-DiscordChannels $application $guild $fake $confirm } 'Missing bot identity rejected before writes'
Check ($state.Writes -eq 12) 'Unverified bot causes no extra writes'
$state.Roles += $botRole
$legacyMembers = @($state.Channels | Where-Object { $_.name -eq 'MEMBERS' })[0]
$state.Channels = @($state.Channels | Where-Object { $_.parent_id -ne $legacyMembers.id })
$legacyMembers.permission_overwrites = @((Get-DiscordChannelPlan $guild $role | Where-Object { $_.name -eq 'MEMBERS' }).permission_overwrites)
Reject { Initialize-DiscordChannels $application $guild $fake $confirm } 'Legacy private parent without bot view requires explicit owner repair'
Check ($state.Writes -eq 12) 'Legacy parent permissions are not silently changed'
$legacyMembers.permission_overwrites = @((Get-DiscordChannelPlan $guild $role $application | Where-Object { $_.name -eq 'MEMBERS' }).permission_overwrites)
$recovered = Initialize-DiscordChannels $application $guild $fake $confirm
Check ($recovered.CreatedChannels -eq 6 -and $recovered.ReusedChannels -eq 5 -and $state.Writes -eq 18) 'Exact owner-repaired parent resumes and creates only missing children'
Write-Output "PASS: $script:checks Discord setup checks (no network or credentials)."
