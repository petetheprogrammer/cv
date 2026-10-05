[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$ApplicationId,
      [Parameter(Mandatory=$true)][string]$GuildId,
      [switch]$Apply)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DiscordSetup.Common.ps1')
Assert-DiscordId $ApplicationId
Assert-DiscordId $GuildId
if (!$Apply) {
    Write-Output 'Preview only: create a zero-permission Subscriber role, START HERE/MEMBERS categories, three welcome channels, five member text channels and one member voice channel. Preserve existing channels. Run with -Apply locally to confirm and authorize.'
    exit 0
}

# The token is requested only in the owner's interactive local window. It is not
# an argument, environment variable, file, transcript, or output. No credentials
# are retained by this setup helper; backend credential provisioning is separate.
$secureToken = Read-Host 'Paste the BOT token here locally (hidden; never in chat)' -AsSecureString
$token = $null
$headers = @{}
try {
    $token = [Net.NetworkCredential]::new('', $secureToken).Password
    if ([string]::IsNullOrWhiteSpace($token) -or $token -match '\s' -or $token.Length -gt 256) { throw 'Invalid bot credential.' }
    $headers = @{Authorization=('Bot ' + $token);'User-Agent'='DiscordBot (https://sleetvision.com, 0.1)'}
    $request = {
        param($method, $path, $body)
        $argsForRequest = @{Method=$method;Uri=('https://discord.com/api/v10/' + $path);Headers=$headers;TimeoutSec=15;MaximumRedirection=0;ErrorAction='Stop'}
        if ($null -ne $body) {
            $argsForRequest.ContentType = 'application/json; charset=utf-8'
            $argsForRequest.Body = [Text.Encoding]::UTF8.GetBytes(($body | ConvertTo-Json -Depth 10 -Compress))
        }
        # Stop on rate limiting/errors rather than blindly repeating a POST that
        # may already have created a channel. Exact-match reruns are safe.
        try { Invoke-RestMethod @argsForRequest }
        catch { throw 'Discord request failed. Check bot installation/permissions or retry later. No provider response or credential is displayed.' }
        Start-Sleep -Milliseconds 500
    }
    $confirm = {
        param([string]$ServerName, [string]$ServerId)
        # Display the untrusted label as plain text, without control/bidi chars.
        $displayName = [regex]::Replace($ServerName, '[\p{C}]', '?')
        (Read-Host "Target server: $displayName ($ServerId). Type CREATE to add subscriber channels; existing channels are preserved") -ceq 'CREATE'
    }
    $result = Initialize-DiscordChannels $ApplicationId $GuildId $request $confirm
    Write-Output ('Created {0} channels/categories; reused {1}. Subscriber Role ID: {2}' -f $result.CreatedChannels,$result.ReusedChannels,$result.SubscriberRoleId)
    Write-Output 'Next: place the bot above Subscriber, remove its Manage Channels permission, and test the MEMBERS category as a non-subscriber. Leave the backend integration disabled until billing and OAuth staging are verified.'
} catch {
    Write-Output 'Setup did not finish. Previously created channels are preserved. Check the selected IDs, bot permissions and matching channel permissions before a safe rerun. No existing channels were deleted or changed.'
    exit 1
} finally {
    $token = $null
    $headers.Clear()
    if ($secureToken) { $secureToken.Dispose() }
}
