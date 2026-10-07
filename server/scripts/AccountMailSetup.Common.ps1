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
