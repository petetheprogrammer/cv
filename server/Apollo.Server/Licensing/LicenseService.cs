using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Apollo.Server.Diagnostics;

namespace Apollo.Server.Licensing;

public sealed class LicenseService(ApolloDbContext db, DeviceProof proof, LeaseSigner signer, SecurityOptions options, TimeProvider clock)
{
    public Task<object> Register(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "register", operation, async account =>
    {
        DeviceProof.RequireRecentLogin(http.User, clock.GetUtcNow());
        var request = DeviceProof.Read<RegisterDevice>(operation.Payload);
        if (request.DisplayName is not { Length: > 0 and <= 100 } || request.Protection is not ("tpm" or "software")) throw new ApiFault(400, "invalid_device");
        var keyId = DeviceProof.KeyClaim(http.User);
        var device = await db.DeviceRegistrations.SingleOrDefaultAsync(x => x.AccountId == account.Id && x.KeyThumbprint == keyId);
        if (device?.RevokedAt is not null) throw new ApiFault(403, "device_revoked");
        if (device is null)
        {
            ProfilePolicy.RequireAcceptance(account);
            if (await db.DeviceRegistrations.CountAsync(x => x.AccountId == account.Id) >= 20) throw new ApiFault(429, "device_limit");
            device = new DeviceRegistration { AccountId = account.Id, KeyThumbprint = keyId,
                PublicKeySpki = Convert.FromBase64String(request.PublicKeySpki), DisplayName = request.DisplayName,
                Protection = request.Protection, FirstSeenAt = clock.GetUtcNow(), LastSeenAt = clock.GetUtcNow() };
            db.DeviceRegistrations.Add(device);
        }
        device.LastIp = http.Connection.RemoteIpAddress?.ToString() ?? "unknown";
        return new { device.Id, deviceId = device.KeyThumbprint, protection = device.Protection, attested = false, sharingEnabled = ProfilePolicy.Accepted(account), policyVersion = ProfilePolicy.Version,
            session = NativeSessionPolicy.Description(http, clock.GetUtcNow()) };
    });

    public Task<object> Resume(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "resume", operation, async account =>
    {
        var now = clock.GetUtcNow();
        var request = DeviceProof.Read<ResumeDevice>(operation.Payload);
        if (!NativeSessionPolicy.Valid(http, http.User, now) || request.ProfileDigest != http.User.FindFirst(NativeSessionPolicy.ProfileClaim)?.Value)
            throw new ApiFault(401, "session_reauthentication_required");
        ProfilePolicy.RequireAcceptance(account);
        var key = DeviceProof.KeyClaim(http.User);
        var device = await db.DeviceRegistrations.SingleOrDefaultAsync(x => x.AccountId == account.Id && x.KeyThumbprint == key && x.RevokedAt == null)
            ?? throw new ApiFault(403, "device_revoked_or_missing");
        device.LastSeenAt = now;
        device.LastIp = http.Connection.RemoteIpAddress?.ToString() ?? "unknown";
        // Resume only an existing identity. No registration, assignment, transfer,
        // redemption, entitlement or execution authorization is created here.
        return new { device.Id, deviceId = device.KeyThumbprint, protection = device.Protection, attested = false,
            sharingEnabled = true, policyVersion = ProfilePolicy.Version, session = NativeSessionPolicy.Description(http, now) };
    });

    public Task<object> Assign(HttpContext http, SignedOperation operation, bool transfer) => proof.Execute<object>(http, transfer ? "transfer" : "activate", operation, async account =>
    {
        var request = DeviceProof.Read<DeviceAction>(operation.Payload);
        return await AssignLocked(http, account, request.DeviceId, transfer);
    });

    // The caller holds the same account lock/transaction used by DeviceProof.
    // Key redemption can therefore activate a PC without consuming a key on failure.
    internal async Task<object> AssignLocked(HttpContext http, Account account, Guid deviceId, bool transfer)
    {
        var now = clock.GetUtcNow();
        DeviceProof.RequireRecentLogin(http.User, now);
        ProfilePolicy.RequireAcceptance(account);
        var device = await GetDevice(http, account.Id, deviceId);
        var assignment = await db.DeviceAssignments.SingleOrDefaultAsync(x => x.AccountId == account.Id);
        if (assignment is null)
        {
            assignment = new DeviceAssignment { AccountId = account.Id, DeviceRegistrationId = device.Id, AssignedAt = now, ExecutableAfter = now };
            db.DeviceAssignments.Add(assignment);
        }
        else if (assignment.DeviceRegistrationId != device.Id)
        {
            if (!transfer) throw new ApiFault(409, "transfer_required");
            if (assignment.AssignedAt.AddSeconds(options.TransferCooldownSeconds) > now) throw new ApiFault(429, "transfer_cooldown");
            // Include every outstanding authorization, including revoked/offline leases.
            // Revocation does not erase a signed lease from an offline PC.
            var expiry = await db.RunLeases.Where(x => x.AccountId == account.Id && x.ExpiresAt > now).MaxAsync(x => (DateTimeOffset?)x.ExpiresAt);
            assignment.DeviceRegistrationId = device.Id;
            assignment.Generation++;
            assignment.AssignedAt = now;
            assignment.ExecutableAfter = expiry ?? now;
            db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = account.Id, Action = "device.transfer", SubjectType = "device", SubjectId = device.Id.ToString(), OccurredAt = now });
        }
        return new { assignment.DeviceRegistrationId, assignment.Generation, assignment.ExecutableAfter };
    }

    public Task<object> Lease(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "lease", operation, async account =>
    {
        ProfilePolicy.RequireAcceptance(account);
        var now = clock.GetUtcNow();
        var request = DeviceProof.Read<LeaseRequest>(operation.Payload);
        var device = await GetDevice(http, account.Id, request.DeviceId);
        var assignment = await db.DeviceAssignments.SingleOrDefaultAsync(x => x.AccountId == account.Id);
        if (assignment is null || assignment.DeviceRegistrationId != device.Id) throw new ApiFault(403, "inactive_device");
        if (assignment.ExecutableAfter > now) throw new ApiFault(409, "previous_lease_pending");
        if (!DeviceProof.IsDigest(request.PackageSha256)) throw new ApiFault(400, "invalid_package");
        var product = await db.Products.SingleOrDefaultAsync(x => x.Key == request.Product && x.IsActive);
        if (product is null) throw new ApiFault(403, "product_unavailable");
        if (!await db.ResourceReleases.AnyAsync(x => x.ProductId == product.Id && x.Sha256 == request.PackageSha256 && x.RetiredAt == null)) throw new ApiFault(403, "package_unavailable");
        var grants = await db.Entitlements.Where(x => x.AccountId == account.Id && x.ProductId == product.Id && x.RevokedAt == null && x.StartsAt <= now && (x.ExpiresAt == null || x.ExpiresAt > now)).ToListAsync();
        if (grants.Count == 0) throw new ApiFault(403, "access_expired_or_missing");
        var expiry = now.AddSeconds(options.LeaseSeconds);
        if (grants.All(x => x.ExpiresAt.HasValue)) expiry = new[] { expiry, grants.Max(x => x.ExpiresAt!.Value) }.Min();
        var lease = new RunLease { AccountId = account.Id, ProductId = product.Id, DeviceRegistrationId = device.Id,
            AssignmentGeneration = assignment.Generation, PackageSha256 = request.PackageSha256,
            IssuedAt = now, ExpiresAt = expiry, TokenDigest = "pending" };
        var token = signer.Sign(lease, device.KeyThumbprint, product.Key, options.Issuer);
        lease.TokenDigest = DeviceProof.Digest(token);
        device.LastSeenAt = now;
        device.LastIp = http.Connection.RemoteIpAddress?.ToString() ?? "unknown";
        db.RunLeases.Add(lease);
        return new { token, serverTime = now, expiresAt = expiry, renewAfterSeconds = Math.Min(300, options.LeaseSeconds / 3) };
    });

    public Task<object> Menu(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "menu-access", operation, async account =>
    {
        ProfilePolicy.RequireAcceptance(account);
        var request = DeviceProof.Read<MenuAccessRequest>(operation.Payload);
        if (string.IsNullOrEmpty(request.Product) || !PaidProducts.All.ContainsKey(request.Product) || request.Nonce == Guid.Empty) throw new ApiFault(400, "invalid_product_or_nonce");
        var now = clock.GetUtcNow();
        var device = await GetDevice(http, account.Id, request.DeviceId);
        var assignment = await db.DeviceAssignments.SingleOrDefaultAsync(x => x.AccountId == account.Id);
        if (assignment?.DeviceRegistrationId != device.Id) throw new ApiFault(403, "inactive_device");
        if (assignment.ExecutableAfter > now) throw new ApiFault(409, "previous_lease_pending");
        var grants = await db.Entitlements.Where(x => x.AccountId == account.Id && x.Product.Key == request.Product &&
            x.Product.IsActive && x.RevokedAt == null && x.StartsAt <= now && (x.ExpiresAt == null || x.ExpiresAt > now)).ToListAsync();
        if (grants.Count == 0) throw new ApiFault(403, "access_expired_or_missing");
        var expires = now.AddMinutes(5);
        if (grants.All(x => x.ExpiresAt.HasValue)) expires = new[] { expires, grants.Max(x => x.ExpiresAt!.Value) }.Min();
        // Observe the transport IP, never a client-supplied address. IP changes
        // are not an exact-match lock and cannot substitute for device proof.
        device.LastIp = http.Connection.RemoteIpAddress?.ToString() ?? "unknown";
        device.LastSeenAt = now;
        return new { token = signer.SignMenu(account.Id, device.Id, device.KeyThumbprint, request.Product, request.Nonce, now, expires, options.Issuer),
            expiresAt = expires, renewAfterSeconds = 120, executionAllowed = false };
    });

    private async Task<DeviceRegistration> GetDevice(HttpContext http, Guid account, Guid deviceId) =>
        await db.DeviceRegistrations.SingleOrDefaultAsync(x => x.Id == deviceId && x.AccountId == account && x.KeyThumbprint == DeviceProof.KeyClaim(http.User) && x.RevokedAt == null)
        ?? throw new ApiFault(403, "wrong_device");
}
