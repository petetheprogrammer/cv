using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Diagnostics;

// Cumulative per-client-run counters make retries and out-of-order delivery idempotent.
public sealed class SwingActivity
{
    public Guid Id { get; set; }
    public Guid AccountId { get; set; }
    public Guid DeviceId { get; set; }
    public long Total { get; set; }
    public DateTimeOffset StartedAt { get; set; }
    public DateTimeOffset UpdatedAt { get; set; }
}

public sealed record ActivityRequest(Guid DeviceId, string ApolloVersion, Guid CounterId, long TotalSwings, string? LeaseDigest);

public sealed class ActivityService(ApolloDbContext db, DeviceProof proof, TimeProvider clock)
{
    public static async Task Delete(ApolloDbContext db, Guid accountId)
    {
        await db.SwingActivities.Where(x => x.AccountId == accountId).ExecuteDeleteAsync();
        await db.DeviceRegistrations.Where(x => x.AccountId == accountId).ExecuteUpdateAsync(update =>
            update.SetProperty(x => x.ApolloVersion, (string?)null).SetProperty(x => x.VersionReportedAt, (DateTimeOffset?)null));
    }
    public Task<object> Report(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "activity", operation, async account =>
    {
        ProfilePolicy.RequireAcceptance(account);
        var value = DeviceProof.Read<ActivityRequest>(operation.Payload);
        if (value.ApolloVersion is not { Length: > 0 and <= 64 } ||
            value.ApolloVersion.Any(c => !char.IsAsciiLetterOrDigit(c) && c is not '.' and not '-' and not '+') ||
            value.TotalSwings is < 0 or > 1_000_000 || (value.TotalSwings > 0 && value.CounterId == Guid.Empty))
            throw new ApiFault(400, "invalid_activity");
        var now = clock.GetUtcNow();
        var device = await db.DeviceRegistrations.SingleOrDefaultAsync(x => x.Id == value.DeviceId && x.AccountId == account.Id &&
            x.KeyThumbprint == DeviceProof.KeyClaim(http.User) && x.RevokedAt == null) ?? throw new ApiFault(403, "wrong_device");
        var counter = value.CounterId == Guid.Empty ? null : await db.SwingActivities.SingleOrDefaultAsync(x => x.Id == value.CounterId);
        if (counter is not null && (counter.AccountId != account.Id || counter.DeviceId != device.Id))
            throw new ApiFault(403, "wrong_activity_owner");
        if (value.TotalSwings > (counter?.Total ?? 0))
        {
            // Reporting cannot mint, renew, transfer or substitute another script's license.
            var assignment = await db.DeviceAssignments.SingleOrDefaultAsync(x => x.AccountId == account.Id);
            if (assignment?.DeviceRegistrationId != device.Id || assignment.ExecutableAfter > now || !DeviceProof.IsDigest(value.LeaseDigest))
                throw new ApiFault(403, "auto_swing_lease_required");
            var lease = await db.RunLeases.Include(x => x.Product).SingleOrDefaultAsync(x => x.TokenDigest == value.LeaseDigest &&
                x.AccountId == account.Id && x.DeviceRegistrationId == device.Id && x.AssignmentGeneration == assignment.Generation &&
                x.RevokedAt == null && x.ExpiresAt > now && x.Product.Key == "auto-swing" && x.Product.IsActive);
            if (lease is null || !await db.Entitlements.AnyAsync(x => x.AccountId == account.Id && x.ProductId == lease.ProductId &&
                x.RevokedAt == null && x.StartsAt <= now && (x.ExpiresAt == null || x.ExpiresAt > now)) ||
                !await db.ResourceReleases.AnyAsync(x => x.ProductId == lease.ProductId && x.Sha256 == lease.PackageSha256 && x.RetiredAt == null))
                throw new ApiFault(403, "auto_swing_lease_required");
            if (counter is null)
            {
                if (await db.SwingActivities.CountAsync(x => x.AccountId == account.Id && x.StartedAt > now.AddDays(-1)) >= 1000)
                    throw new ApiFault(429, "activity_daily_limit");
                counter = new SwingActivity { Id = value.CounterId, AccountId = account.Id, DeviceId = device.Id, StartedAt = now };
                db.SwingActivities.Add(counter);
            }
            counter.Total = value.TotalSwings;
            counter.UpdatedAt = now;
        }
        device.ApolloVersion = value.ApolloVersion;
        device.VersionReportedAt = now;
        http.Response.Headers.CacheControl = "no-store";
        return new { acceptedTotal = counter?.Total ?? 0, reportedAt = now };
    });
}
