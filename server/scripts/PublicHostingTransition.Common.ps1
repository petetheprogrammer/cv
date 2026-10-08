# Pure candidate construction. The returned JSON contains secrets: capture it in
# memory and write only within the existing protected deployment/verified backup.
function New-PublicLicensingConfiguration([string]$Json) {
    $config=$Json|ConvertFrom-Json
    if($config.PublicHosting.Enabled -or $config.Bootstrap -or !$config.AccountMail.Enabled){throw 'Expected private deployment with mail enabled and no owner bootstrap.'}
    $endpoints=@($config.Kestrel.Endpoints.PSObject.Properties)
    if($endpoints.Count -ne 1 -or $endpoints[0].Value.Url -cne 'https://127.0.0.1:7443' -or $config.Security.Issuer -cne 'https://localhost:7443/') {throw 'Unexpected source listeners or issuer.'}
    if(!$endpoints[0].Value.Certificate.Path){throw 'Existing origin TLS certificate is required.'}
    $connection=[System.Data.Common.DbConnectionStringBuilder]::new();$connection.set_ConnectionString([string]$config.ConnectionStrings.Apollo)
    if($connection.get_Item('host') -ne '127.0.0.1' -or $connection.get_Item('port') -ne '15432' -or $connection.get_Item('database') -ne 'apollo_staging'){throw 'Unexpected source database.'}
    $admin=$endpoints[0].Value
    $ingress=($admin|ConvertTo-Json -Depth 32)|ConvertFrom-Json
    $ingress.Url='https://127.0.0.1:7444'
    # ASP.NET merges endpoint names across JSON providers; renaming LocalHttp
    # to Admin would leave the bundled default HTTP listener in the merged tree.
    $listeners=[ordered]@{}
    $listeners[$endpoints[0].Name]=$admin
    if($listeners.Contains('Ingress')){throw 'Source endpoint name conflicts with ingress.'}
    $listeners['Ingress']=$ingress
    $config.Kestrel.Endpoints=[pscustomobject]$listeners
    $config.Security.Issuer='https://api.sleetvision.com/'
    $config|Add-Member -Force -NotePropertyName AllowedHosts -NotePropertyValue 'api.sleetvision.com;localhost;127.0.0.1'
    $config|Add-Member -Force -NotePropertyName PublicHosting -NotePropertyValue ([pscustomobject]@{Enabled=$true;Host='api.sleetvision.com';IngressPort=7444;RequireVerifiedEmail=$true;RequireOwnerMfa=$true})
    return ($config|ConvertTo-Json -Depth 32)
}

function Test-PublicLicensingOrigin([string]$CertificatePath) {
    # curl verifies localhost's existing certificate; Host selects exact ingress.
    $base=@('--silent','--show-error','--max-time','5','--cacert',$CertificatePath,'--header','Host: api.sleetvision.com')
    foreach($path in @('/owner','/OWNER/users','/owner/keys','/owner/sign-in-checks','/health/live','/health/ready','/unknown')){
        $status=& curl.exe @base --output NUL --write-out '%{http_code}' ("https://localhost:7444"+$path)
        if($LASTEXITCODE -or $status -ne '404'){throw 'An owner/health/unknown path escaped ingress denial.'}
    }
    foreach($path in @('/api/account','/api/devices/challenge','/api/devices/register')){
        $method=if($path -eq '/api/account'){'GET'}else{'POST'}
        $status=& curl.exe @base --request $method --output NUL --write-out '%{http_code}' ("https://localhost:7444"+$path)
        if($LASTEXITCODE -or $status -ne '401'){throw 'Anonymous native request was not rejected.'}
    }
    $status=& curl.exe @base --header 'X-Forwarded-Host: localhost:7443' --header 'X-Forwarded-For: 127.0.0.1' --header 'X-Forwarded-Proto: https' --output NUL --write-out '%{http_code}' https://localhost:7444/owner
    if($LASTEXITCODE -or $status -ne '404'){throw 'Spoofed forwarding escaped the ingress boundary.'}
    $status=& curl.exe --silent --max-time 5 --cacert $CertificatePath --output NUL --write-out '%{http_code}' https://localhost:7444/account/login
    if($LASTEXITCODE -or $status -ne '404'){throw 'Wrong-host ingress accepted.'}
    $body=& curl.exe @base --fail https://localhost:7444/.well-known/openid-configuration
    if($LASTEXITCODE){throw 'Public OIDC discovery unavailable.'}
    $oidc=($body -join "`n")|ConvertFrom-Json
    if($oidc.issuer -cne 'https://api.sleetvision.com/' -or $oidc.authorization_endpoint -cne 'https://api.sleetvision.com/connect/authorize' -or $oidc.token_endpoint -cne 'https://api.sleetvision.com/connect/token'){throw 'Public OIDC endpoint mismatch.'}
    $body=& curl.exe @base --fail https://localhost:7444/.well-known/apollo-lease-key
    if($LASTEXITCODE){throw 'Public lease key unavailable.'}
    return (($body -join "`n")|ConvertFrom-Json)
}
