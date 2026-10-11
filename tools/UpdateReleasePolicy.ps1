# Build-time trust is carried into a local publication receipt. This file never
# chooses an authority from downloaded metadata or changes the customer's trust.
function Assert-ApolloBetaUpdateConfig($Build) {
    if ($Build.channel -cne 'beta' -or $Build.accessTeam -or $Build.accessAudience) { throw 'Beta updates require their own channel without private Access authentication.' }
    $url = $null
    if (![uri]::TryCreate([string]$Build.manifestUrl, [UriKind]::Absolute, [ref]$url) -or
        $url.Scheme -cne 'https' -or !$url.Host -or $url.UserInfo -or $url.Query -or $url.Fragment -or
        !$url.AbsolutePath.EndsWith('/manifest.json', [StringComparison]::Ordinal)) { throw 'Beta updates require an explicit HTTPS manifest.json feed without credentials, query or fragment.' }
    try { $spki = [Convert]::FromBase64String([string]$Build.publicSpki) } catch { throw 'Invalid beta update public key.' }
    # DER SubjectPublicKeyInfo for id-ecPublicKey / prime256v1, uncompressed point.
    $prefix = '3059301306072a8648ce3d020106082a8648ce3d03010703420004'
    if ($spki.Length -ne 91 -or [BitConverter]::ToString($spki,0,27).Replace('-','').ToLowerInvariant() -cne $prefix -or
        [Convert]::ToBase64String($spki) -cne $Build.publicSpki) { throw 'Expected a canonical P-256 beta update public key.' }
    return $url
}
