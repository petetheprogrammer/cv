namespace Apollo.Server.Models;

// Only presentation data reaches the views. Digests and encrypted key material
// stay in the service; plaintext is supplied only after an explicit owner POST.
public sealed class OwnerKeyRow
{
    public Guid Id { get; init; }
    public string Hint { get; init; } = "";
    public string Product { get; init; } = "";
    public bool ProductEnabled { get; init; }
    public int Days { get; init; }
    public bool CanReveal { get; init; }
    public DateTimeOffset CreatedAt { get; init; }
    public DateTimeOffset RedeemBefore { get; init; }
    public DateTimeOffset? RedeemedAt { get; init; }
    public DateTimeOffset? RevokedAt { get; init; }
    public Guid? AccountId { get; init; }
    public string? Email { get; init; }
    public bool AccountDisabled { get; init; }
    public bool HasGrant { get; init; }
    public DateTimeOffset? AccessStartsAt { get; init; }
    public DateTimeOffset? AccessEndsAt { get; init; }
    public DateTimeOffset? GrantRevokedAt { get; init; }

    public string Status(DateTimeOffset now) => RevokedAt != null || GrantRevokedAt != null ? "Revoked"
        : !ProductEnabled ? "Product disabled"
        : RedeemedAt == null ? (RedeemBefore <= now ? "Redemption expired" : "Ready to redeem")
        : !HasGrant ? "Access unavailable"
        : AccountDisabled ? "Account disabled"
        : AccessEndsAt <= now ? "Access expired"
        : AccessStartsAt > now ? "Not started" : "Active";
}

public sealed record OwnerKeyProduct(string Key, string Name);
public sealed record OwnerKeyList(IReadOnlyList<OwnerKeyRow> Keys, IReadOnlyList<OwnerKeyProduct> Products, DateTimeOffset Now);
public sealed record OwnerKeyDetails(OwnerKeyRow Key, DateTimeOffset Now, string? Plaintext = null, string? Error = null);
