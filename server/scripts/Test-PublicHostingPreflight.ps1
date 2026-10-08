[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$ConfigPath,[string]$CandidateDirectory='')
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
# Read only; never print configuration, credentials, key bytes, or customer data.
try {
    if(![IO.Path]::IsPathRooted($ConfigPath) -or $ConfigPath.StartsWith('\\')){throw 'Use protected local configuration.'}
    $config=Get-Content -LiteralPath $ConfigPath -Raw | ConvertFrom-Json
    $hosting=$config.PublicHosting
    if(!$hosting.Enabled -or !$hosting.RequireVerifiedEmail -or !$hosting.RequireOwnerMfa){throw 'Public mode must require verified email and owner MFA.'}
    if($hosting.Host -notmatch '^[a-z0-9-]+\.sleetvision\.com$' -or $config.Security.Issuer -cne ('https://'+$hosting.Host+'/')){throw 'Issuer/hostname mismatch.'}
    if($hosting.IngressPort -ne 7444){throw 'This deployment uses ingress 7444 and admin 7443.'}
    $urls=@($config.Kestrel.Endpoints.PSObject.Properties | ForEach-Object {$_.Value.Url})
    if($urls.Count -ne 2 -or $urls -cnotcontains 'https://127.0.0.1:7443' -or $urls -cnotcontains 'https://127.0.0.1:7444'){throw 'Require exactly two loopback HTTPS endpoints.'}
    if($CandidateDirectory){
        # Check shipped defaults as well as protected JSON. ASP.NET merges keys,
        # it does not replace a whole endpoint dictionary with a later provider.
        $defaults=Get-Content -LiteralPath (Join-Path $CandidateDirectory 'appsettings.json') -Raw|ConvertFrom-Json
        $names=@($config.Kestrel.Endpoints.PSObject.Properties.Name)
        foreach($endpoint in $defaults.Kestrel.Endpoints.PSObject.Properties){
            if($endpoint.Name -notin $names){throw 'Bundled endpoint would survive configuration merging.'}
        }
        if(@(Get-ChildItem -LiteralPath $CandidateDirectory -Filter 'appsettings.*.json' -File).Count){throw 'Review environment-specific published settings before transition.'}
    }
    $allowed=@($config.AllowedHosts.Split(';'))
    if($allowed -contains '*' -or $allowed -cnotcontains $hosting.Host -or $allowed -cnotcontains 'localhost'){throw 'Allow only the explicit public hostname and local administration hosts.'}
    if(!$config.AccountMail.Enabled -or !$config.AccountMail.ApiKey -or $config.AccountMail.DailyLimit -notin (1..90)){throw 'Configured bounded email delivery is required.'}
    $connection=New-Object System.Data.Common.DbConnectionStringBuilder;$connection.set_ConnectionString([string]$config.ConnectionStrings.Apollo)
    if($connection.get_Item('host') -ne '127.0.0.1' -or $connection.get_Item('port') -ne '15432' -or $connection.get_Item('database') -ne 'apollo_staging'){throw 'Unexpected database; preserve the existing private staging cluster.'}
    foreach($property in @('SigningCertificatePath','EncryptionCertificatePath','LeaseKeyPath')){if(!(Test-Path -LiteralPath $config.Security.$property -PathType Leaf)){throw 'Existing signing material is missing.'}}
    Write-Output 'PASS: Configuration shape, isolated listeners, issuer, email and key-file presence. No deployment or DNS changes performed.'
    Write-Output 'Still required: real delivery, verified owner MFA, certificate trust/renewal, backups on second PC, external ingress/PKCE and access-control acceptance.'
} catch {Write-Output 'FAILED: Public hosting preflight. Check the protected configuration against docs/public-licensing-hosting.md locally; configuration and exception details are intentionally not printed.';exit 1} finally {$config=$null;$connection=$null}
