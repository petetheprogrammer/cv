using Apollo.Server.Data;

namespace Apollo.Server.Models;

// Explicit display allowlist. Never pass Identity entities, hashes, stamps,
// authenticator secrets, mail tokens or redemption-key material to these views.
public sealed class OwnerUserRow
{
    public Guid Id { get; init; }
    public string? Email { get; init; }
    public AccountRole Role { get; init; }
    public DateTimeOffset CreatedAt { get; init; }
    public DateTimeOffset? DisabledAt { get; init; }
    public bool HasLogin { get; init; }
    public bool EmailConfirmed { get; init; }
    public bool TwoFactorEnabled { get; init; }
    public int ActiveLicenses { get; init; }
    public int RegisteredPcs { get; init; }
    public long SwingTriggers { get; init; }
    public DateTimeOffset? LastSwingReport { get; init; }
    public IReadOnlyList<OwnerDeviceSummary> Devices { get; set; } = [];
}

public sealed record OwnerDeviceSummary(string Name, DateTimeOffset? RevokedAt,
    string? ApolloVersion, DateTimeOffset? VersionReportedAt);

public sealed record OwnerUserList(string Search, int Page, int PageSize, int Total, IReadOnlyList<OwnerUserRow> Users, string ApolloVersion = "")
{
    public bool HasNext => (long)Page * PageSize < Total;
}

public sealed record OwnerUserDetails(OwnerUserRow User, bool ProfileAccepted,
    DateTimeOffset? ProfileAcceptedAt, DateTimeOffset? LockedUntil, DateTimeOffset Now,
    IReadOnlyList<OwnerUserLicense> Licenses, IReadOnlyList<OwnerUserDevice> Devices,
    IReadOnlyList<OwnerUserTicket> Tickets, string? DiscordUserId);

public sealed class OwnerUserLicense
{
    public string Product { get; init; } = "";
    public bool ProductEnabled { get; init; }
    public EntitlementSource Source { get; init; }
    public DateTimeOffset StartsAt { get; init; }
    public DateTimeOffset? ExpiresAt { get; init; }
    public DateTimeOffset? RevokedAt { get; init; }
    public string Status(DateTimeOffset now, bool accountEnabled) => RevokedAt != null ? "Revoked"
        : ExpiresAt <= now ? "Expired" : StartsAt > now ? "Not started"
        : !ProductEnabled ? "Product disabled" : !accountEnabled ? "Account disabled" : "Active";
}

public sealed record OwnerUserDevice(Guid Id, string Name, string DeviceId, string Protection,
    DateTimeOffset LastSeenAt, DateTimeOffset? RevokedAt, bool Assigned, string? ApolloVersion,
    DateTimeOffset? VersionReportedAt, long SwingTriggers);
public sealed record OwnerUserTicket(Guid Id, string Subject, DateTimeOffset CreatedAt);
