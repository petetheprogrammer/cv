using System.ComponentModel.DataAnnotations;
using Microsoft.AspNetCore.Identity;

namespace Apollo.Server.Data;

public sealed class AuthUser : IdentityUser<Guid>;

public sealed class DeviceChallenge
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid AccountId { get; set; }
    [MaxLength(32)] public required string Purpose { get; set; }
    [MaxLength(64)] public required string Thumbprint { get; set; }
    [MaxLength(64)] public required string PayloadDigest { get; set; }
    [MaxLength(64)] public required string TokenDigest { get; set; }
    [MaxLength(64)] public required string Nonce { get; set; }
    public DateTimeOffset ExpiresAt { get; set; }
    public DateTimeOffset? UsedAt { get; set; }
}

public sealed class DiagnosticReport
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid AccountId { get; set; }
    public Guid DeviceId { get; set; }
    public DateTimeOffset CollectedAt { get; set; }
    public DateTimeOffset ReceivedAt { get; set; }
    public DateTimeOffset DeleteAfter { get; set; }
    [MaxLength(256)] public string Gpu { get; set; } = "unknown";
    [MaxLength(128)] public string Driver { get; set; } = "unknown";
    [MaxLength(128)] public string WindowsBuild { get; set; } = "unknown";
    [MaxLength(64)] public string ApolloVersion { get; set; } = "unknown";
    [MaxLength(128)] public string Script { get; set; } = "unknown";
    [MaxLength(64)] public required string ObservedIp { get; set; }
    public required string ProfileJson { get; set; }
}

public sealed class SupportTicket
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid AccountId { get; set; }
    public Guid? ReportId { get; set; }
    [MaxLength(160)] public required string Subject { get; set; }
    [MaxLength(4000)] public required string Message { get; set; }
    public DateTimeOffset CreatedAt { get; set; }
}
