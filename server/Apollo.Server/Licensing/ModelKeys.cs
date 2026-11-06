using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using System.Text.Json;
using Apollo.Server.Data;
using Apollo.Server.Diagnostics;
using Apollo.Server.Security;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Licensing;

public sealed class ProtectedModel
{
    public Guid Id { get; set; }
    public Guid ProductId { get; set; }
    public Product Product { get; set; } = null!;
    public required string ContainerSha256 { get; set; }
    public required string ManifestHashesJson { get; set; }
    public required string ProtectedKey { get; set; }
    public DateTimeOffset CreatedAt { get; set; }
    public DateTimeOffset? RevokedAt { get; set; }
}
public sealed record ModelKeyRequest(string KeyId, string Product, string ContainerSha256, string ManifestSha256, Guid DeviceId, string LeaseDigest);
public sealed record ModelKeyImport(string KeyId, string Product, string ContainerSha256, string[] ManifestHashes, string KeyEnvelope);

public sealed class ModelKeys(ApolloDbContext db, DeviceProof proof, IDataProtectionProvider protection, SecurityOptions security, TimeProvider clock)
{
    private IDataProtector Protector(Guid id) => protection.CreateProtector("Apollo.ModelKey.v1", id.ToString("N"));
    public string ImportPublicKey()
    {
        using var certificate=X509CertificateLoader.LoadPkcs12FromFile(security.EncryptionCertificatePath,security.EncryptionCertificatePassword);
        using var rsa=certificate.GetRSAPublicKey() ?? throw new InvalidOperationException("Model import requires the server RSA encryption authority.");
        return Convert.ToBase64String(rsa.ExportSubjectPublicKeyInfo());
    }
    public async Task Register(ModelKeyImport value, Guid owner)
    {
        if (!Guid.TryParseExact(value.KeyId,"N",out var id) || id==Guid.Empty || !PaidProducts.All.ContainsKey(value.Product ?? "") ||
            !DeviceProof.IsDigest(value.ContainerSha256) || value.ManifestHashes is not {Length: >0 and <=64} ||
            value.ManifestHashes.Any(x=>!DeviceProof.IsDigest(x)) || value.ManifestHashes.Distinct().Count()!=value.ManifestHashes.Length ||
            value.KeyEnvelope is not {Length: >0 and <=2048}) throw new ApiFault(400,"invalid_model_registration");
        var hashes=value.ManifestHashes.Order(StringComparer.Ordinal).ToArray();
        var binding=$"apollo-model-registration-v1\n{id:N}\n{value.Product}\n{value.ContainerSha256}\n{string.Join(',',hashes)}";
        byte[] opened;
        using (var certificate=X509CertificateLoader.LoadPkcs12FromFile(security.EncryptionCertificatePath,security.EncryptionCertificatePassword))
        using (var rsa=certificate.GetRSAPrivateKey() ?? throw new InvalidOperationException("Missing model import authority."))
        {
            try { opened=rsa.Decrypt(Convert.FromBase64String(value.KeyEnvelope),RSAEncryptionPadding.OaepSHA256); }
            catch (Exception error) when(error is CryptographicException or FormatException) { throw new ApiFault(400,"invalid_model_key_envelope"); }
        }
        try
        {
            if(opened.Length!=64 || !CryptographicOperations.FixedTimeEquals(opened.AsSpan(32),SHA256.HashData(Encoding.UTF8.GetBytes(binding))))
                throw new ApiFault(400,"model_registration_binding_mismatch");
            var product=await db.Products.SingleOrDefaultAsync(x=>x.Key==value.Product && x.IsActive) ?? throw new ApiFault(400,"product_unavailable");
            var json=JsonSerializer.Serialize(hashes);
            var existing=await db.ProtectedModels.SingleOrDefaultAsync(x=>x.Id==id);
            if(existing is not null)
            {
                var previous=Protector(id).Unprotect(existing.ProtectedKey);
                if(existing.RevokedAt is not null || existing.ProductId!=product.Id || existing.ContainerSha256!=value.ContainerSha256 ||
                    existing.ManifestHashesJson!=json || !CryptographicOperations.FixedTimeEquals(Convert.FromBase64String(previous),opened.AsSpan(0,32)))
                    throw new ApiFault(409,"model_registration_conflict");
                return;
            }
            db.ProtectedModels.Add(new(){Id=id,ProductId=product.Id,ContainerSha256=value.ContainerSha256,ManifestHashesJson=json,
                ProtectedKey=Protector(id).Protect(Convert.ToBase64String(opened,0,32)),CreatedAt=clock.GetUtcNow()});
            db.AdminAuditEvents.Add(new(){ActorAccountId=owner,Action="model.register",SubjectType="model",SubjectId=id.ToString(),OccurredAt=clock.GetUtcNow()});
            await db.SaveChangesAsync();
        }
        finally { CryptographicOperations.ZeroMemory(opened); }
    }
    public Task<object> Release(HttpContext http,SignedOperation operation)=>proof.Execute<object>(http,"model-key",operation,async account=>
    {
        ProfilePolicy.RequireAcceptance(account);
        var value=DeviceProof.Read<ModelKeyRequest>(operation.Payload);
        if(!Guid.TryParseExact(value.KeyId,"N",out var id) || !DeviceProof.IsDigest(value.ContainerSha256) ||
           !DeviceProof.IsDigest(value.ManifestSha256) || !DeviceProof.IsDigest(value.LeaseDigest))throw new ApiFault(400,"invalid_model_request");
        var model=await db.ProtectedModels.Include(x=>x.Product).SingleOrDefaultAsync(x=>x.Id==id && x.RevokedAt==null);
        if(model is null || !model.Product.IsActive || model.Product.Key!=value.Product || model.ContainerSha256!=value.ContainerSha256 ||
           !(JsonSerializer.Deserialize<string[]>(model.ManifestHashesJson) ?? []).Contains(value.ManifestSha256))throw new ApiFault(403,"model_unavailable_for_script");
        var lease=await RequireLicense(http,account.Id,value.Product,value.DeviceId,value.LeaseDigest);
        // No entitlement, activation, transfer or lease is created by key access.
        http.Response.Headers.CacheControl="no-store";
        return new {keyId=id.ToString("N"),product=value.Product,containerSha256=value.ContainerSha256,manifestSha256=value.ManifestSha256,
            key=Protector(id).Unprotect(model.ProtectedKey),expiresAt=lease.ExpiresAt.ToUnixTimeSeconds()};
    });

    public async Task<RunLease> RequireLicense(HttpContext http,Guid account,string product,Guid deviceId,string digest)
    {
        var now=clock.GetUtcNow();
        if(!PaidProducts.All.ContainsKey(product ?? "") || !DeviceProof.IsDigest(digest))throw new ApiFault(400,"invalid_model_request");
        var productId=await db.Products.Where(x=>x.Key==product && x.IsActive).Select(x=>(Guid?)x.Id).SingleOrDefaultAsync()
            ?? throw new ApiFault(403,"model_license_required");
        var key=DeviceProof.KeyClaim(http.User);
        var device=await db.DeviceRegistrations.SingleOrDefaultAsync(x=>x.Id==deviceId && x.AccountId==account && x.KeyThumbprint==key && x.RevokedAt==null);
        var assignment=await db.DeviceAssignments.SingleOrDefaultAsync(x=>x.AccountId==account);
        if(device is null || assignment?.DeviceRegistrationId!=device.Id || assignment.ExecutableAfter>now)throw new ApiFault(403,"inactive_device");
        var lease=await db.RunLeases.SingleOrDefaultAsync(x=>x.TokenDigest==digest && x.AccountId==account && x.DeviceRegistrationId==device.Id &&
            x.ProductId==productId && x.AssignmentGeneration==assignment.Generation && x.RevokedAt==null && x.ExpiresAt>now);
        if(lease is null || !await db.ResourceReleases.AnyAsync(x=>x.ProductId==productId && x.Sha256==lease.PackageSha256 && x.RetiredAt==null) ||
            !await db.Entitlements.AnyAsync(x=>x.AccountId==account && x.ProductId==productId && x.RevokedAt==null && x.StartsAt<=now && (x.ExpiresAt==null || x.ExpiresAt>now)))
            throw new ApiFault(403,"model_license_required");
        return lease;
    }
}
