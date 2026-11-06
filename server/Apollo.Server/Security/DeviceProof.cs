using System.Security.Claims;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using Apollo.Server.Data;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Security;

public sealed class ApiFault(int status, string code) : Exception(code)
{
    public int Status { get; } = status;
    public string Code { get; } = code;
}

public sealed record SignedOperation(Guid ChallengeId, string Signature, string Payload);
public sealed record ChallengeRequest(string Purpose, string PayloadDigest);
public sealed record RegisterDevice(string PublicKeySpki, string DisplayName, string Protection);
public sealed record DeviceAction(Guid DeviceId);
public sealed record ResumeDevice(string ProfileDigest);
public sealed record LeaseRequest(Guid DeviceId, string Product, string PackageSha256);
public sealed record MenuAccessRequest(Guid DeviceId, string Product, Guid Nonce);

public sealed class DeviceProof(ApolloDbContext db, TimeProvider clock)
{
    public static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web)
    {
        UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow,
        MaxDepth = 8
    };
    public static readonly HashSet<string> Purposes = ["register", "resume", "model-key", "model-assignment", "activate", "transfer", "lease", "menu-access", "profile", "activity", "ticket", "revoke-sharing", "delete-reports", "accept-sharing", "redeem", "redeem-activate"];
    public static string Digest(string text) => Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(text)));
    public static string KeyId(byte[] spki) => Convert.ToHexStringLower(SHA256.HashData(spki));
    public static Guid AccountId(ClaimsPrincipal principal) => Guid.TryParse(principal.FindFirstValue("sub"), out var id) ? id : throw new ApiFault(401, "sign_in_required");
    public static string KeyClaim(ClaimsPrincipal principal) => principal.FindFirstValue("dkey") ?? throw new ApiFault(401, "device_key_required");
    public static string TokenDigest(HttpContext http) => Digest(http.Request.Headers.Authorization.ToString());
    public static string Message(DeviceChallenge c) => $"apollo-proof-v1\n{c.Id:D}\n{c.Nonce}\n{c.Purpose}\n{c.AccountId:D}\n{c.Thumbprint}\n{c.PayloadDigest}\n{c.TokenDigest}";
    public static T Read<T>(string payload) => JsonSerializer.Deserialize<T>(payload, Json) ?? throw new ApiFault(400, "invalid_payload");

    public async Task<object> Challenge(HttpContext http, ChallengeRequest request)
    {
        if (!Purposes.Contains(request.Purpose) || !IsDigest(request.PayloadDigest)) throw new ApiFault(400, "invalid_challenge");
        var accountId = AccountId(http.User);
        if (!await db.Accounts.AnyAsync(x => x.Id == accountId && x.DisabledAt == null)) throw new ApiFault(403, "account_unavailable");
        var challenge = new DeviceChallenge
        {
            AccountId = accountId, Purpose = request.Purpose, PayloadDigest = request.PayloadDigest,
            Thumbprint = KeyClaim(http.User), TokenDigest = TokenDigest(http),
            Nonce = Convert.ToBase64String(RandomNumberGenerator.GetBytes(32)),
            ExpiresAt = clock.GetUtcNow().AddMinutes(2)
        };
        db.DeviceChallenges.Add(challenge);
        await db.SaveChangesAsync();
        return new { challenge.Id, message = Message(challenge), challenge.ExpiresAt };
    }

    public async Task<T> Execute<T>(HttpContext http, string purpose, SignedOperation operation, Func<Account, Task<T>> action)
    {
        if (operation.Payload is null || Encoding.UTF8.GetByteCount(operation.Payload) > 64 * 1024 || operation.Signature is null || operation.Signature.Length > 128)
            throw new ApiFault(400, "invalid_proof");
        var accountId = AccountId(http.User);
        await using var tx = await db.Database.BeginTransactionAsync();
        // All account state transitions, including first activation and sharing revocation,
        // acquire this same row lock. PostgreSQL serializes concurrent requests per account.
        var account = await db.Accounts.FromSqlInterpolated($"SELECT * FROM \"Accounts\" WHERE \"Id\" = {accountId} FOR UPDATE").SingleOrDefaultAsync();
        if (account is null || account.DisabledAt is not null) throw new ApiFault(403, "account_unavailable");
        var challenge = await db.DeviceChallenges.SingleOrDefaultAsync(x => x.Id == operation.ChallengeId);
        var now = clock.GetUtcNow();
        if (challenge is null || challenge.AccountId != accountId || challenge.UsedAt is not null || challenge.ExpiresAt <= now ||
            challenge.Purpose != purpose || challenge.Thumbprint != KeyClaim(http.User) || challenge.PayloadDigest != Digest(operation.Payload) || challenge.TokenDigest != TokenDigest(http))
            throw new ApiFault(403, "invalid_or_replayed_proof");
        byte[] spki;
        if (purpose == "register")
        {
            var registration = Read<RegisterDevice>(operation.Payload);
            if (registration.PublicKeySpki is null || registration.PublicKeySpki.Length > 256) throw new ApiFault(400, "invalid_device_key");
            spki = Convert.FromBase64String(registration.PublicKeySpki);
        }
        else
        {
            var device = await db.DeviceRegistrations.SingleOrDefaultAsync(x => x.AccountId == accountId && x.KeyThumbprint == challenge.Thumbprint && x.RevokedAt == null);
            if (device is null) throw new ApiFault(403, "register_device_first");
            spki = device.PublicKeySpki;
        }
        if (KeyId(spki) != challenge.Thumbprint) throw new ApiFault(403, "wrong_device_key");
        using var key = ECDsa.Create();
        key.ImportSubjectPublicKeyInfo(spki, out var read);
        if (read != spki.Length || key.ExportParameters(false).Curve.Oid.Value != ECCurve.NamedCurves.nistP256.Oid.Value ||
            !key.VerifyData(Encoding.UTF8.GetBytes(Message(challenge)), Convert.FromBase64String(operation.Signature), HashAlgorithmName.SHA256, DSASignatureFormat.IeeeP1363FixedFieldConcatenation))
            throw new ApiFault(403, "invalid_device_signature");
        challenge.UsedAt = now;
        var result = await action(account);
        await db.SaveChangesAsync();
        await tx.CommitAsync();
        return result;
    }

    public static bool IsDigest(string? value) => value is { Length: 64 } && value.All(c => c is >= '0' and <= '9' or >= 'a' and <= 'f');
    public static void RequireRecentLogin(ClaimsPrincipal principal, DateTimeOffset now)
    {
        if (!long.TryParse(principal.FindFirstValue("auth_time"), out var authTime) || authTime > now.ToUnixTimeSeconds() + 30 || now.ToUnixTimeSeconds() - authTime > 300)
            throw new ApiFault(403, "reauthentication_required");
    }
}
