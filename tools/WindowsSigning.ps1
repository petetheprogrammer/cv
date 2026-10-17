# Shared, offline validation. Dot-sourcing never logs in or contacts Azure.
foreach ($module in @('Microsoft.PowerShell.Utility','Microsoft.PowerShell.Security')) {
    Import-Module (Join-Path $PSHOME "Modules/$module/$module.psd1") -ErrorAction Stop
}
function Read-ApolloSigningMetadata([string]$Path) {
    $file = Get-Item -LiteralPath $Path -ErrorAction Stop
    if ($file.PSIsContainer -or $file.Length -gt 4096) { throw 'Signing metadata must be a small JSON file.' }
    try { $value = Get-Content -Raw -LiteralPath $file.FullName | ConvertFrom-Json } catch { throw 'Invalid signing metadata JSON.' }
    $fields = @('Endpoint','CodeSigningAccountName','CertificateProfileName')
    if (@($value.PSObject.Properties.Name).Count -ne 3 -or @($value.PSObject.Properties.Name | Where-Object { $_ -cnotin $fields }).Count) { throw 'Signing metadata permits only the three public account/profile fields; never credentials.' }
    if ($value.Endpoint -isnot [string] -or $value.Endpoint -cnotmatch '^https://[a-z0-9]{2,24}\.codesigning\.azure\.net/?$' -or
        $value.CodeSigningAccountName -isnot [string] -or $value.CodeSigningAccountName -cnotmatch '^[a-zA-Z0-9-]{3,64}$' -or
        $value.CertificateProfileName -isnot [string] -or $value.CertificateProfileName -cnotmatch '^[a-zA-Z0-9-]{1,100}$') { throw 'Invalid public Microsoft signing endpoint/account/profile.' }
    return $value
}
function Assert-ApolloPublisher([string]$File, [string]$Subject) {
    $signature = Get-AuthenticodeSignature -LiteralPath $File
    if ($signature.Status -ne 'Valid' -or !$signature.SignerCertificate -or !$signature.TimeStamperCertificate -or
        $signature.SignerCertificate.Subject -cne $Subject) { throw 'Windows signature, trusted timestamp or expected publisher verification failed.' }
}
function Assert-ApolloSignedPackage([string]$Package, [string]$Installer, [string]$Subject, [string]$VerificationDirectory, [bool]$HasAccessHelper) {
    Assert-ApolloPublisher $Installer $Subject
    New-Item -ItemType Directory -Path $VerificationDirectory -ErrorAction Stop | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::OpenRead($Package)
    try {
        $required = @('Apollo.exe','apollo_protected_worker.exe','apollo_titan_program.exe','python-runtime/apollo_python.exe','Squirrel.exe','Apollo private test_ExecutionStub.exe')
        $pinned = @{'velopack_libc_win_x64_msvc.dll'='3387c5f362501374b2f2d942466c3ec565ac573ec24e3d6e7679c0b8e7828b12'}
        if ($HasAccessHelper) { $pinned['cloudflared-access.exe']='f096265ec2fcbe9bb6e2d64268db167ced3fcbb83d894bdb9e2fcdb26f2ea7e2' }
        foreach ($name in ($required + @($pinned.Keys))) {
            $entries = @($zip.Entries | Where-Object { $_.FullName -ceq ('lib/app/' + $name) })
            if ($entries.Count -ne 1 -or $entries[0].Length -gt 256MB) { throw 'Missing, duplicate or oversized signing evidence in package.' }
            $path = Join-Path $VerificationDirectory $name
            New-Item -ItemType Directory -Path (Split-Path -Parent $path) -Force | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entries[0], $path, $false)
            if ($pinned.ContainsKey($name)) {
                if ((Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant() -ne $pinned[$name]) { throw 'Signing changed a pinned third-party runtime.' }
            } else { Assert-ApolloPublisher $path $Subject }
        }
    } finally { $zip.Dispose() }
}
