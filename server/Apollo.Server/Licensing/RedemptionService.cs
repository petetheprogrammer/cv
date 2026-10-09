using System.Security.Cryptography;
using Apollo.Server.Data;
using Apollo.Server.Diagnostics;
using Apollo.Server.Security;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Licensing;

public sealed record RedeemRequest(string Key);
public sealed record ActivateKeyRequest(string Key, Guid DeviceId);
public sealed class RedemptionService(ApolloDbContext db, DeviceProof proof, TimeProvider clock, LicenseService licensing,
    IDataProtectionProvider protection)
{
    private IDataProtector Protector(Guid id) => protection.CreateProtector("Apollo.RedemptionKey.OwnerReveal.v1", id.ToString("N"));

    public async Task<string> Issue(Account owner, string product, int days)
    {
        if (owner.Role != AccountRole.Owner || owner.DisabledAt != null) throw new ApiFault(403, "owner_required");
        if (days is < 1 or > 366) throw new ApiFault(400, "invalid_duration");
        var item = await db.Products.SingleOrDefaultAsync(x => x.Key == product && x.IsActive)
            ?? throw new ApiFault(400, "product_unavailable");
        // Redemption still uses the digest. The recoverable copy uses the existing
        // certificate-protected, persistent key ring and is bound to this row ID.
        // Plaintext never goes into storage, audit data, cookies or TempData.
        var random = Convert.ToHexString(RandomNumberGenerator.GetBytes(20));
        var key = "SV-" + string.Join('-', Enumerable.Range(0, 8).Select(i => random.Substring(i * 5, 5)));
        var row = new RedemptionKey { Digest = DeviceProof.Digest(key), Hint = random[^8..],
            ProductId = item.Id, Days = days, CreatedAt = clock.GetUtcNow(), RedeemBefore = clock.GetUtcNow().AddDays(90) };
        row.ProtectedKey = Protector(row.Id).Protect(key);
        db.RedemptionKeys.Add(row);
        Audit(owner.Id, "key.issue", row.Id);
        await db.SaveChangesAsync();
        return key;
    }

    public async Task<string> Reveal(Account owner, Guid id)
    {
        if (owner.Role != AccountRole.Owner || owner.DisabledAt != null) throw new ApiFault(403, "owner_required");
        var row = await db.RedemptionKeys.AsNoTracking().SingleOrDefaultAsync(x => x.Id == id)
            ?? throw new ApiFault(404, "key_unavailable");
        if (row.ProtectedKey == null) throw new ApiFault(409, "key_not_retained");
        string key;
        try { key = Protector(row.Id).Unprotect(row.ProtectedKey); }
        catch (CryptographicException) { throw new ApiFault(409, "key_reveal_unavailable"); }
        if (DeviceProof.Digest(key) != row.Digest) throw new ApiFault(409, "key_reveal_unavailable");
        Audit(owner.Id, "key.reveal", row.Id);
        await db.SaveChangesAsync();
        return key;
    }

    public Task<object> Redeem(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "redeem", operation,
        account => RedeemLocked(account, DeviceProof.Read<RedeemRequest>(operation.Payload).Key));

    public Task<object> Activate(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "redeem-activate", operation, async account =>
    {
        var request = DeviceProof.Read<ActivateKeyRequest>(operation.Payload);
        var access = await RedeemLocked(account, request.Key);
        var device = await licensing.AssignLocked(http, account, request.DeviceId, false);
        // Both writes commit together. A conflict/stale login/invalid device rolls
        // back the key and grant too. This is not an execution lease.
        return new { access, device };
    });

    // Caller must hold the account row lock/transaction (same order as DeviceProof).
    public async Task<object> RedeemLocked(Account account, string? supplied)
    {
        ProfilePolicy.RequireAcceptance(account);
        if (supplied is null || supplied.Length > 80) throw new ApiFault(400, "key_unavailable");
        var digest = DeviceProof.Digest(supplied.Trim().ToUpperInvariant());
        var row = await db.RedemptionKeys.FromSqlInterpolated($"SELECT * FROM \"RedemptionKeys\" WHERE \"Digest\" = {digest} FOR UPDATE").SingleOrDefaultAsync();
        var now = clock.GetUtcNow();
        if (row is null || row.RevokedAt != null || row.RedeemBefore <= now || row.RedeemedAt != null ||
            !await db.Products.AnyAsync(x => x.Id == row.ProductId && x.IsActive)) throw new ApiFault(400, "key_unavailable");
        // Duration begins on redemption; another key extends the latest remaining
        // entitlement rather than losing days. Revoked grants never extend it.
        var previous = await db.Entitlements.Where(x => x.AccountId == account.Id && x.ProductId == row.ProductId &&
            x.RevokedAt == null && x.StartsAt <= now && x.ExpiresAt > now).MaxAsync(x => (DateTimeOffset?)x.ExpiresAt);
        var end = (previous ?? now).AddDays(row.Days);
        var entitlement = new Entitlement { AccountId = account.Id, ProductId = row.ProductId,
            Source = EntitlementSource.ManualKey, StartsAt = now, ExpiresAt = end };
        db.Entitlements.Add(entitlement);
        row.RedeemedAt = now; row.RedeemedBy = account.Id; row.EntitlementId = entitlement.Id;
        Audit(account.Id, "key.redeem", row.Id);
        return new { expiresAt = end };
    }

    public async Task Revoke(Account owner, Guid id)
    {
        if (owner.Role != AccountRole.Owner || owner.DisabledAt != null) throw new ApiFault(403, "owner_required");
        await using var tx = await db.Database.BeginTransactionAsync();
        var row = await db.RedemptionKeys.FromSqlInterpolated($"SELECT * FROM \"RedemptionKeys\" WHERE \"Id\" = {id} FOR UPDATE").SingleOrDefaultAsync()
            ?? throw new ApiFault(404, "key_unavailable");
        row.RevokedAt = clock.GetUtcNow();
        if (row.EntitlementId is { } grant)
            await db.Entitlements.Where(x => x.Id == grant).ExecuteUpdateAsync(s => s.SetProperty(x => x.RevokedAt, clock.GetUtcNow()));
        Audit(owner.Id, "key.revoke", id);
        await db.SaveChangesAsync(); await tx.CommitAsync();
    }

    private void Audit(Guid actor, string action, Guid id) => db.AdminAuditEvents.Add(new()
    { ActorAccountId = actor, Action = action, SubjectType = "redemption", SubjectId = id.ToString(), OccurredAt = clock.GetUtcNow() });
}
