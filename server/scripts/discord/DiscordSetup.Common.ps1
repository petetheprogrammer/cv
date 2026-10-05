Set-StrictMode -Version Latest

function Assert-DiscordId([string]$Value) {
    [UInt64]$parsed = 0
    if ($Value -cnotmatch '^[1-9][0-9]{16,19}$' -or ![UInt64]::TryParse($Value, [ref]$parsed)) {
        throw 'Invalid Discord identifier. Use an ID, not a token or URL.'
    }
}

function Get-DiscordChannelPlan([string]$GuildId, [string]$RoleId) {
    Assert-DiscordId $GuildId
    Assert-DiscordId $RoleId
    if ($GuildId -eq $RoleId) { throw 'Subscriber cannot be @everyone.' }
    [UInt64]$view = 1024
    [UInt64]$read = 65536
    [UInt64]$sendAndThreads = 2048 + 34359738368 + 68719476736 + 274877906944
    [UInt64]$chat = $view + $read + 2048 + 64 + 16384 + 32768 + 262144 + 274877906944
    [UInt64]$voice = 1048576 + 2097152 + 33554432
    $lobby = @(@{id=$GuildId;type=0;allow=[string]($view+$read);deny=[string]$sendAndThreads})
    $members = @(@{id=$GuildId;type=0;allow='0';deny=[string]$view},
        @{id=$RoleId;type=0;allow=[string]($chat+$voice);deny='0'})
    $announcements = @(@{id=$GuildId;type=0;allow='0';deny=[string]$view},
        @{id=$RoleId;type=0;allow=[string]($view+$read);deny=[string]$sendAndThreads})
    @(
        @{name='START HERE';type=4;parent=$null;permission_overwrites=$lobby}
        @{name='MEMBERS';type=4;parent=$null;permission_overwrites=$members}
        @{name='welcome';type=0;parent='START HERE';permission_overwrites=$lobby}
        @{name='rules';type=0;parent='START HERE';permission_overwrites=$lobby}
        @{name='subscribe-and-renew';type=0;parent='START HERE';permission_overwrites=$lobby}
        @{name='announcements';type=0;parent='MEMBERS';permission_overwrites=$announcements}
        @{name='general';type=0;parent='MEMBERS';permission_overwrites=$members}
        @{name='script-chat';type=0;parent='MEMBERS';permission_overwrites=$members}
        @{name='setup-help';type=0;parent='MEMBERS';permission_overwrites=$members}
        @{name='suggestions';type=0;parent='MEMBERS';permission_overwrites=$members}
        @{name='Members Voice';type=2;parent='MEMBERS';permission_overwrites=$members}
    )
}

function Get-DiscordPermissionSignature($Overwrites) {
    (@($Overwrites | ForEach-Object { '{0}:{1}:{2}:{3}' -f $_.id,$_.type,$_.allow,$_.deny } | Sort-Object)) -join '|'
}

# Inject the REST function so tests cannot contact Discord. Existing channels are
# never deleted, moved or silently re-permissioned. Safe partial reruns reuse only
# an exact matching role/category/channel.
function Initialize-DiscordChannels([string]$ApplicationId, [string]$GuildId, [scriptblock]$Request, [scriptblock]$Confirm) {
    Assert-DiscordId $ApplicationId
    Assert-DiscordId $GuildId
    $app = & $Request 'GET' 'oauth2/applications/@me' $null
    if ($app.id -ne $ApplicationId) { throw 'The supplied bot does not belong to the selected application.' }
    $guild = & $Request 'GET' "guilds/$GuildId" $null
    # Names are mutable labels, not identities. Always verify the pinned server
    # ID and let the owner confirm its current name before any writes.
    if ($guild.id -cne $GuildId) { throw 'The returned server ID does not match the selected server; no changes made.' }
    if (!(& $Confirm ([string]$guild.name) ([string]$guild.id))) { throw 'Setup cancelled before any changes.' }
    # Windows PowerShell Invoke-RestMethod emits JSON arrays as one pipeline
    # object. Enumerate explicitly before comparing individual roles/channels.
    $roles = @(& $Request 'GET' "guilds/$GuildId/roles" $null | Write-Output)
    $found = @($roles | Where-Object { $_.name -ceq 'Subscriber' })
    if ($found.Count -gt 1) { throw 'Multiple Subscriber roles exist. Resolve them manually first.' }
    if ($found.Count -eq 1) {
        $role = $found[0]
        if ($role.managed -or [string]$role.permissions -ne '0') { throw 'Existing Subscriber role is not a safe zero-permission role.' }
    } else {
        $role = & $Request 'POST' "guilds/$GuildId/roles" @{name='Subscriber';permissions='0';hoist=$true;mentionable=$false}
    }
    Assert-DiscordId $role.id
    $channels = @(& $Request 'GET' "guilds/$GuildId/channels" $null | Write-Output)
    $categoryIds = @{}
    $created = 0
    $reused = 0
    foreach ($entry in (Get-DiscordChannelPlan $GuildId $role.id)) {
        $parentId = if ($entry.parent) { $categoryIds[$entry.parent] } else { $null }
        if ($entry.parent -and !$parentId) { throw 'Category setup incomplete.' }
        $matches = @($channels | Where-Object { $_.name -ceq $entry.name -and $_.type -eq $entry.type -and $_.parent_id -eq $parentId })
        if ($matches.Count -gt 1) { throw 'Ambiguous existing channel. No existing channel was modified.' }
        if ($matches.Count -eq 1) {
            $channel = $matches[0]
            if ((Get-DiscordPermissionSignature $channel.permission_overwrites) -cne (Get-DiscordPermissionSignature $entry.permission_overwrites)) {
                throw 'Existing channel permissions differ. Review manually; no existing channel was modified.'
            }
            $reused++
        } else {
            $body = @{name=$entry.name;type=$entry.type;permission_overwrites=$entry.permission_overwrites}
            if ($parentId) { $body.parent_id = $parentId }
            $channel = & $Request 'POST' "guilds/$GuildId/channels" $body
            Assert-DiscordId $channel.id
            $created++
        }
        if ($entry.type -eq 4) { $categoryIds[$entry.name] = $channel.id }
    }
    [PSCustomObject]@{GuildId=$GuildId;SubscriberRoleId=$role.id;CreatedChannels=$created;ReusedChannels=$reused}
}
