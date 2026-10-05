namespace Apollo.Server.Data;

// No Discord access/refresh token, email, messages, or profile is persisted.
public sealed class DiscordLink
{
    public Guid AccountId { get; set; }
    public required string DiscordUserId { get; set; }
    // Remember the managed target so a configuration change cannot strand old roles.
    public required string GuildId { get; set; }
    public required string RoleId { get; set; }
    public DateTimeOffset LinkedAt { get; set; }
    public DateTimeOffset? DisconnectRequestedAt { get; set; }
    public DateTimeOffset NextAttemptAt { get; set; }
    public DateTimeOffset? LastCheckedAt { get; set; }
    public string Status { get; set; } = "queued";
    public int Failures { get; set; }
}

public sealed class DiscordLinkAttempt
{
    public Guid AccountId { get; set; }
    public required string NonceDigest { get; set; }
    public DateTimeOffset ExpiresAt { get; set; }
}
