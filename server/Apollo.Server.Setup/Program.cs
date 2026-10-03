using System.Security.AccessControl;
using System.Security.Principal;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text.Json;

if (args.Length != 1) throw new ArgumentException("Supply one NEW, absolute staging-directory path. This tool does not configure production.");
var root = Path.GetFullPath(args[0]);
if (!Path.IsPathFullyQualified(args[0]) || Directory.Exists(root) || Path.GetPathRoot(root) == root)
    throw new InvalidOperationException("Staging target must be a new named directory, not a volume root or an existing directory.");
Directory.CreateDirectory(root);
if (OperatingSystem.IsWindows())
{
    var acl = new DirectorySecurity(); acl.SetAccessRuleProtection(true, false);
    var inheritance = InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit;
    acl.AddAccessRule(new FileSystemAccessRule(WindowsIdentity.GetCurrent().User!, FileSystemRights.FullControl, inheritance, PropagationFlags.None, AccessControlType.Allow));
    acl.AddAccessRule(new FileSystemAccessRule(new SecurityIdentifier(WellKnownSidType.LocalSystemSid, null), FileSystemRights.FullControl, inheritance, PropagationFlags.None, AccessControlType.Allow));
    new DirectoryInfo(root).SetAccessControl(acl);
}
else File.SetUnixFileMode(root, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
foreach (var name in new[] { "sign", "encrypt", "https" })
{
    using var key = RSA.Create(3072);
    var request = new CertificateRequest("CN=Apollo staging " + name, key, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1);
    request.CertificateExtensions.Add(new X509KeyUsageExtension(name == "encrypt" ? X509KeyUsageFlags.KeyEncipherment : X509KeyUsageFlags.DigitalSignature, true));
    if (name == "https")
    {
        var san = new SubjectAlternativeNameBuilder(); san.AddDnsName("localhost"); san.AddIpAddress(System.Net.IPAddress.Loopback); request.CertificateExtensions.Add(san.Build());
        request.CertificateExtensions.Add(new X509EnhancedKeyUsageExtension(new System.Security.Cryptography.OidCollection { new("1.3.6.1.5.5.7.3.1") }, false));
    }
    using var certificate = request.CreateSelfSigned(DateTimeOffset.UtcNow.AddMinutes(-5), DateTimeOffset.UtcNow.AddDays(90));
    File.WriteAllBytes(Path.Combine(root, name + ".pfx"), certificate.Export(X509ContentType.Pfx));
    if (name == "https")
    {
        File.WriteAllBytes(Path.Combine(root, "https-public.cer"), certificate.Export(X509ContentType.Cert));
        File.WriteAllText(Path.Combine(root, "https-public.pem"), certificate.ExportCertificatePem());
    }
}
using var lease = ECDsa.Create(ECCurve.NamedCurves.nistP256);
File.WriteAllText(Path.Combine(root, "lease.pem"), lease.ExportECPrivateKeyPem());
Directory.CreateDirectory(Path.Combine(root, "packages"));
var config = new Dictionary<string, object?>
{
    ["ConnectionStrings"] = new { Apollo = Environment.GetEnvironmentVariable("APOLLO_STAGING_CONNECTION") ?? "Host=127.0.0.1;Port=15432;Database=apollo_staging;Username=apollo_staging;Password=REPLACE_IN_PROTECTED_CONFIG" },
    ["Kestrel"] = new { Endpoints = new { LocalHttp = new { Url = "https://127.0.0.1:7443", Certificate = new { Path = Path.Combine(root, "https.pfx") } } } },
    ["Storage"] = new { ArtifactRoot = Path.Combine(root, "packages") },
    ["AllowedHosts"] = "localhost;127.0.0.1",
    ["Security"] = new { Issuer = "https://localhost:7443/", SigningCertificatePath = Path.Combine(root,"sign.pfx"), EncryptionCertificatePath = Path.Combine(root,"encrypt.pfx"), LeaseKeyPath = Path.Combine(root,"lease.pem"), LeaseSeconds = 900, TransferCooldownSeconds = 86400, RetentionDays = 30 }
};
File.WriteAllText(Path.Combine(root, "apollo-staging.json"), JsonSerializer.Serialize(config, new JsonSerializerOptions { WriteIndented = true }));
// Public material only. Never emit the connection string or private keys.
Console.WriteLine("Created protected staging configuration: " + Path.Combine(root, "apollo-staging.json"));
Console.WriteLine("APOLLO_AUTH_ISSUER=https://localhost:7443/");
Console.WriteLine("APOLLO_LEASE_SPKI=" + Convert.ToBase64String(lease.ExportSubjectPublicKeyInfo()));
Console.WriteLine("The HTTPS certificate is NOT trusted automatically. Import https-public.cer into the current user's Trusted Root store only after explicitly approving this local development certificate.");
