namespace Apollo.Server.Data;

public enum AccountRole
{
    Customer,
    Owner
}

public enum SubscriptionState
{
    Incomplete,
    Active,
    PastDue,
    Canceled,
    Expired
}

public enum EntitlementSource
{
    OwnerGrant,
    Subscription,
    Bundle,
    ManualKey
}

public enum ReleaseChannel
{
    Beta,
    Stable
}

public sealed class Account
{
    public DateTimeOffset? DiagnosticsAcceptedAt { get; set; }
    public string? DiagnosticsPolicyVersion { get; set; }
    public Guid Id { get; set; } = Guid.NewGuid();
    public required string Subject { get; set; }
    public string? Email { get; set; }
    public AccountRole Role { get; set; }
    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset? DisabledAt { get; set; }
}

public sealed class Product
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public required string Key { get; set; }
    public required string DisplayName { get; set; }
    public string Description { get; set; } = string.Empty;
    public bool IsActive { get; set; } = true;
    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
}

public sealed class BillingPrice
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid ProductId { get; set; }
    public Product Product { get; set; } = null!;
    public required string Provider { get; set; }
    public required string ProviderPriceId { get; set; }
    public long UnitAmountMinor { get; set; }
    public required string Currency { get; set; }
    public string BillingInterval { get; set; } = "month";
    public bool IsActive { get; set; } = true;
}

public sealed class Subscription
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid AccountId { get; set; }
    public Account Account { get; set; } = null!;
    public Guid BillingPriceId { get; set; }
    public BillingPrice BillingPrice { get; set; } = null!;
    public required string Provider { get; set; }
    public required string ProviderSubscriptionId { get; set; }
    public SubscriptionState State { get; set; }
    public DateTimeOffset? PaidThrough { get; set; }
    public bool CancelAtPeriodEnd { get; set; }
    public DateTimeOffset UpdatedAt { get; set; } = DateTimeOffset.UtcNow;
}

public sealed class Entitlement
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid AccountId { get; set; }
    public Account Account { get; set; } = null!;
    public Guid ProductId { get; set; }
    public Product Product { get; set; } = null!;
    public Guid? SubscriptionId { get; set; }
    public Subscription? Subscription { get; set; }
    public EntitlementSource Source { get; set; }
    public DateTimeOffset StartsAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset? ExpiresAt { get; set; }
    public DateTimeOffset? RevokedAt { get; set; }
}

public sealed class DeviceRegistration
{
    public string? ApolloVersion { get; set; }
    public DateTimeOffset? VersionReportedAt { get; set; }
    public string Protection { get; set; } = "unknown";
    public string? LastIp { get; set; }
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid AccountId { get; set; }
    public Account Account { get; set; } = null!;
    public required string KeyThumbprint { get; set; }
    public required byte[] PublicKeySpki { get; set; }
    public string DisplayName { get; set; } = string.Empty;
    public DateTimeOffset FirstSeenAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset LastSeenAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset? RevokedAt { get; set; }
}

public sealed class DeviceAssignment
{
    public DateTimeOffset ExecutableAfter { get; set; }
    public Guid AccountId { get; set; }
    public Account Account { get; set; } = null!;
    public Guid DeviceRegistrationId { get; set; }
    public DeviceRegistration DeviceRegistration { get; set; } = null!;
    public long Generation { get; set; } = 1;
    public DateTimeOffset AssignedAt { get; set; } = DateTimeOffset.UtcNow;
}

public sealed class RunLease
{
    public string PackageSha256 { get; set; } = string.Empty;
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid AccountId { get; set; }
    public Account Account { get; set; } = null!;
    public Guid ProductId { get; set; }
    public Product Product { get; set; } = null!;
    public Guid DeviceRegistrationId { get; set; }
    public DeviceRegistration DeviceRegistration { get; set; } = null!;
    public long AssignmentGeneration { get; set; }
    public required string TokenDigest { get; set; }
    public DateTimeOffset IssuedAt { get; set; }
    public DateTimeOffset ExpiresAt { get; set; }
    public DateTimeOffset? RevokedAt { get; set; }
}

public sealed class ResourceRelease
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid ProductId { get; set; }
    public Product Product { get; set; } = null!;
    public required string Version { get; set; }
    public ReleaseChannel Channel { get; set; }
    public required string ObjectKey { get; set; }
    public required string Sha256 { get; set; }
    public long SizeBytes { get; set; }
    public DateTimeOffset PublishedAt { get; set; }
    public DateTimeOffset? RetiredAt { get; set; }
}

public sealed class ProcessedBillingEvent
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public required string Provider { get; set; }
    public required string ProviderEventId { get; set; }
    public required string PayloadSha256 { get; set; }
    public DateTimeOffset ReceivedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset? ProcessedAt { get; set; }
}

public sealed class AdminAuditEvent
{
    public long Id { get; set; }
    public Guid? ActorAccountId { get; set; }
    public Account? ActorAccount { get; set; }
    public required string Action { get; set; }
    public required string SubjectType { get; set; }
    public required string SubjectId { get; set; }
    public string DataJson { get; set; } = "{}";
    public DateTimeOffset OccurredAt { get; set; } = DateTimeOffset.UtcNow;
}
