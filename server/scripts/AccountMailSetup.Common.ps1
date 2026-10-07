# Local operator helpers. No real server configuration is modified here.
function Assert-MailSetupRoot([string]$Root) {
    if ($Root -notmatch '^[A-Za-z]:[\\/]' -or $Root.StartsWith('\\')) { throw 'Use an existing absolute local staging directory.' }
    $full=[IO.Path]::GetFullPath($Root).TrimEnd('\')
    foreach ($path in @($full,(Join-Path $full 'apollo-staging.json'))) {
        for ($part=$path; $part; $part=Split-Path -Parent $part) {
            if (!(Test-Path -LiteralPath $part) -or ((Get-Item -LiteralPath $part -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw 'Missing or redirected staging path.'
            }
        }
    }
    if (!(Test-Path -LiteralPath (Join-Path $full 'apollo-staging.json') -PathType Leaf)) { throw 'Existing staging configuration required.' }
    return $full
}

function Save-PendingMailCredential([string]$Root,[Security.SecureString]$ApiKey) {
    $full=Assert-MailSetupRoot $Root
    if ($null -eq $ApiKey -or $ApiKey.Length -lt 16 -or $ApiKey.Length -gt 256) { throw 'Enter a valid sending-only API key.' }
    $pointer=[Runtime.InteropServices.Marshal]::SecureStringToBSTR($ApiKey)
    try {
        $plain=[Runtime.InteropServices.Marshal]::PtrToStringBSTR($pointer)
        if ($plain -notmatch '^re_[A-Za-z0-9_-]+$') { throw 'Enter a valid sending-only API key.' }
    } finally { $plain=$null; [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($pointer) }
    $directory=Join-Path $full ('mail-setup-'+[guid]::NewGuid().ToString('N'))
    $null=New-Item -ItemType Directory -Path $directory -ErrorAction Stop
    # Set a private ACL while the directory is empty, before persisting anything.
    $acl=[Security.AccessControl.DirectorySecurity]::new()
    $acl.SetAccessRuleProtection($true,$false)
    foreach ($sid in @([Security.Principal.WindowsIdentity]::GetCurrent().User.Value,'S-1-5-18')) {
        $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.SecurityIdentifier]::new($sid),'FullControl','ContainerInherit,ObjectInherit','None','Allow'))
    }
    Set-Acl -LiteralPath $directory -AclObject $acl
    $pending=Join-Path $directory 'pending-mail.json'
    $payload=@{schema=1;from='SleetVision <accounts@mail.sleetvision.com>';dailyLimit=90;enabled=$false;
        apiKeyDpapi=(ConvertFrom-SecureString $ApiKey);createdUtc=[DateTime]::UtcNow.ToString('o')}
    $bytes=[Text.Encoding]::UTF8.GetBytes(($payload | ConvertTo-Json))
    $stream=[IO.File]::Open($pending,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try { $stream.Write($bytes,0,$bytes.Length) } finally { $stream.Dispose(); $payload=$null }
    return $directory
}

function Test-PendingMailProvider([Security.SecureString]$ApiKey) {
    Add-Type -AssemblyName System.Net.Http
    $handler=[Net.Http.HttpClientHandler]::new(); $handler.AllowAutoRedirect=$false
    $client=[Net.Http.HttpClient]::new($handler); $client.Timeout=[TimeSpan]::FromSeconds(20)
    $request=[Net.Http.HttpRequestMessage]::new([Net.Http.HttpMethod]::Post,'https://api.resend.com/emails')
    $pointer=[Runtime.InteropServices.Marshal]::SecureStringToBSTR($ApiKey)
    $response=$null
    try {
        $request.Headers.Authorization=[Net.Http.Headers.AuthenticationHeaderValue]::new('Bearer',[Runtime.InteropServices.Marshal]::PtrToStringBSTR($pointer))
        $request.Headers.Add('Idempotency-Key',('apollo-sender-setup-'+[guid]::NewGuid().ToString('N')))
        # Official provider simulation address: no customer or owner mailbox data.
        $body=@{from='SleetVision <accounts@mail.sleetvision.com>';to=@('delivered@resend.dev');subject='SleetVision sender setup test';text='Harmless sender configuration test. No account information, credentials or sign-in links are included.'} | ConvertTo-Json
        $request.Content=[Net.Http.StringContent]::new($body,[Text.Encoding]::UTF8,'application/json')
        $response=$client.SendAsync($request,[Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
        return @{accepted=[bool]$response.IsSuccessStatusCode;httpStatus=[int]$response.StatusCode;realMailboxDeliveryVerified=$false}
    } catch { return @{accepted=$false;httpStatus=0;realMailboxDeliveryVerified=$false} }
    finally {
        [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($pointer)
        if($response){$response.Dispose()}; $request.Dispose(); $client.Dispose(); $handler.Dispose()
    }
}

function New-PrivateMailConfiguration([string]$ConfigJson,[object]$Pending) {
    $config=$ConfigJson|ConvertFrom-Json
    if($config.PublicHosting.Enabled -or $config.AccountMail.Enabled -or $config.Bootstrap){throw 'Only an existing private deployment with mail disabled is supported.'}
    $urls=@($config.Kestrel.Endpoints.PSObject.Properties|ForEach-Object {$_.Value.Url})
    if($urls.Count -ne 1 -or $urls[0] -cne 'https://127.0.0.1:7443' -or $config.Security.Issuer -cne 'https://localhost:7443/'){throw 'Preserve private loopback hosting.'}
    $connection=[System.Data.Common.DbConnectionStringBuilder]::new();$connection.set_ConnectionString([string]$config.ConnectionStrings.Apollo)
    if($connection.get_Item('host') -ne '127.0.0.1' -or $connection.get_Item('port') -ne '15432' -or $connection.get_Item('database') -ne 'apollo_staging'){throw 'Unexpected staging database.'}
    if($Pending.schema -ne 1 -or $Pending.from -cne 'SleetVision <accounts@mail.sleetvision.com>' -or $Pending.dailyLimit -ne 90 -or $Pending.enabled){throw 'Unexpected pending mail settings.'}
    $secure=ConvertTo-SecureString $Pending.apiKeyDpapi
    try {
        $credential=[PSCredential]::new('Resend',$secure)
        $plain=$credential.GetNetworkCredential().Password
        if($plain -notmatch '^re_[A-Za-z0-9_-]{13,253}$'){throw 'Invalid pending credential.'}
        $config|Add-Member -NotePropertyName AccountMail -NotePropertyValue @{Enabled=$true;From=$Pending.from;ApiKey=$plain;DailyLimit=90} -Force
        # Caller must capture this in memory and write ONLY to protected config.
        return ($config|ConvertTo-Json -Depth 32)
    } finally {$plain=$null;$credential=$null;$secure.Dispose();$connection=$null;$config=$null}
}

function Set-PrivateMailConfigurationFile([string]$ConfigPath,[string]$Json) {
    $directory=Assert-MailSetupRoot (Split-Path -Parent $ConfigPath)
    if([IO.Path]::GetFullPath($ConfigPath) -ine (Join-Path $directory 'apollo-staging.json')){throw 'Unexpected configuration target.'}
    $originalAcl=Get-Acl -LiteralPath $ConfigPath
    $temporary=Join-Path $directory ('mail-config-'+[guid]::NewGuid().ToString('N')+'.tmp')
    try {
        $stream=[IO.File]::Open($temporary,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None);$stream.Dispose()
        Set-Acl -LiteralPath $temporary -AclObject $originalAcl
        [IO.File]::WriteAllText($temporary,$Json)
        # Windows PowerShell converts $null to an empty string for this overload.
        # File.Replace requires a CLR null to omit the backup pathname.
        [IO.File]::Replace($temporary,$ConfigPath,[NullString]::Value)
        if((Get-Acl -LiteralPath $ConfigPath).Sddl -cne $originalAcl.Sddl){throw 'Configuration ACL changed unexpectedly.'}
    } finally {
        # Only our exact temporary file; never enumerate/delete deployment files.
        if([IO.File]::Exists($temporary)){[IO.File]::Delete($temporary)}
    }
}
