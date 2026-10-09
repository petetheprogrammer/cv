[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][guid]$TunnelId,
    [Parameter(Mandatory=$true)][string]$CredentialPath
)
$ErrorActionPreference = 'Stop'
if ($CredentialPath -match "[\x00-\x1f']" -or $CredentialPath -notmatch '^[a-zA-Z]:[\\/]') {
    throw 'Credentials must use a fully qualified local drive path without quotes or control characters.'
}
# No hostname, origin URL, private-network route, remote config or proxy target.
# The final catch-all is the ONLY ingress. Health is not application readiness.
@"
tunnel: $TunnelId
credentials-file: '$CredentialPath'
metrics: 127.0.0.1:20241
no-autoupdate: true
loglevel: warn
ingress:
  - service: http_status:404
"@
