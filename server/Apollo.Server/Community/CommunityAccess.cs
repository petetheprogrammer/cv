using Apollo.Server.Data;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Community;

public sealed class CommunityAccess(ApolloDbContext db, TimeProvider clock)
{
    // Billing ingestion must verify provider events before writing these records.
    // Explicit owner-issued manual keys also qualify once redeemed. Test grants,
    // trials, checkout redirects and client claims grant NOTHING.
    public Task<bool> IsPaid(Guid accountId, CancellationToken ct = default)
    {
        var now = clock.GetUtcNow();
        return db.Entitlements.AnyAsync(e => e.AccountId == accountId && e.Account.DisabledAt == null
            && e.Product.IsActive
            && e.RevokedAt == null
            && e.StartsAt <= now && (e.ExpiresAt == null || e.ExpiresAt > now)
            && (e.Source == EntitlementSource.ManualKey || e.Source == EntitlementSource.Subscription
            && e.Subscription != null && e.Subscription.AccountId == accountId
            && e.Subscription.BillingPrice.ProductId == e.ProductId
            && e.Subscription.State == SubscriptionState.Active && e.Subscription.PaidThrough > now), ct);
    }
}
