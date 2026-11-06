using System.Security.Cryptography;
using System.Text.Json;
using Apollo.Server.Data;
using Microsoft.IdentityModel.Tokens;

namespace Apollo.Server.Security;

public sealed class LeaseSigner : IDisposable
{
    private readonly ECDsa key;
    private readonly string publicSpki;
    public string KeyId { get; }
    public LeaseSigner(SecurityOptions config)
    {
        key = ECDsa.Create();
        key.ImportFromPem(File.ReadAllText(config.LeaseKeyPath));
        if (key.ExportParameters(false).Curve.Oid.Value != ECCurve.NamedCurves.nistP256.Oid.Value) throw new InvalidOperationException("Lease key must be P-256.");
        KeyId = DeviceProof.KeyId(key.ExportSubjectPublicKeyInfo());
        publicSpki = Convert.ToBase64String(key.ExportSubjectPublicKeyInfo());
    }
    public object PublicKey() => new { kid = KeyId, algorithm = "ES256", spki = publicSpki };
    // UI-only capability: different audience/type, never accepted as a run lease.
    public string SignMenu(Guid account, Guid device, string deviceKey, string product, Guid nonce,
        DateTimeOffset issued, DateTimeOffset expires, string issuer)
    {
        var header = Base64UrlEncoder.Encode(JsonSerializer.SerializeToUtf8Bytes(new { alg = "ES256", typ = "apollo-menu+jwt", kid = KeyId }));
        var payload = Base64UrlEncoder.Encode(JsonSerializer.SerializeToUtf8Bytes(new {
            iss = issuer, aud = "apollo-settings", sub = account, device, device_key = deviceKey,
            product, nonce, jti = Guid.NewGuid(), iat = issued.ToUnixTimeSeconds(), nbf = issued.ToUnixTimeSeconds(), exp = expires.ToUnixTimeSeconds()
        }));
        var unsigned = header + "." + payload;
        byte[] signature;
        lock (key) signature = key.SignData(System.Text.Encoding.ASCII.GetBytes(unsigned), HashAlgorithmName.SHA256, DSASignatureFormat.IeeeP1363FixedFieldConcatenation);
        return unsigned + "." + Base64UrlEncoder.Encode(signature);
    }
    public string Sign(RunLease lease, string deviceKey, string product, string issuer)
    {
        var header = Base64UrlEncoder.Encode(JsonSerializer.SerializeToUtf8Bytes(new { alg = "ES256", typ = "apollo-lease+jwt", kid = KeyId }));
        var payload = Base64UrlEncoder.Encode(JsonSerializer.SerializeToUtf8Bytes(new
        {
            iss = issuer, aud = "apollo-worker", sub = lease.AccountId, device = lease.DeviceRegistrationId,
            device_key = deviceKey, product, package_sha256 = lease.PackageSha256, jti = lease.Id,
            generation = lease.AssignmentGeneration, iat = lease.IssuedAt.ToUnixTimeSeconds(),
            nbf = lease.IssuedAt.ToUnixTimeSeconds(), exp = lease.ExpiresAt.ToUnixTimeSeconds()
        }));
        var unsigned = header + "." + payload;
        byte[] signature;
        lock (key) signature = key.SignData(System.Text.Encoding.ASCII.GetBytes(unsigned), HashAlgorithmName.SHA256, DSASignatureFormat.IeeeP1363FixedFieldConcatenation);
        return unsigned + "." + Base64UrlEncoder.Encode(signature);
    }
    // Model selection is not an execution capability: separate type/audience.
    public string SignModel(Guid account,Guid device,string deviceKey,Guid nonce,Apollo.Server.Licensing.ModelBundle bundle,
        DateTimeOffset issued,DateTimeOffset expires,string issuer)
    {
        var header=Base64UrlEncoder.Encode(JsonSerializer.SerializeToUtf8Bytes(new{alg="ES256",typ="apollo-model+jwt",kid=KeyId}));
        var payload=Base64UrlEncoder.Encode(JsonSerializer.SerializeToUtf8Bytes(new{iss=issuer,aud="apollo-model-cache",sub=account,device,device_key=deviceKey,
            nonce,iat=issued.ToUnixTimeSeconds(),exp=Math.Min(expires.ToUnixTimeSeconds(),issued.AddMinutes(5).ToUnixTimeSeconds()),
            bundle=JsonSerializer.SerializeToElement(bundle,DeviceProof.Json)}));
        var unsigned=header+"."+payload;byte[] signature;
        lock(key)signature=key.SignData(System.Text.Encoding.ASCII.GetBytes(unsigned),HashAlgorithmName.SHA256,DSASignatureFormat.IeeeP1363FixedFieldConcatenation);
        return unsigned+"."+Base64UrlEncoder.Encode(signature);
    }
    public void Dispose() => key.Dispose();
}
