using System.ComponentModel.DataAnnotations;

namespace Apollo.Server.Data;

public sealed class RedemptionKey
{
    public Guid Id { get; set; } = Guid.NewGuid();
    [MaxLength(64)] public required string Digest { get; set; }
    [MaxLength(8)] public required string Hint { get; set; }
    [MaxLength(1024)] public string? ProtectedKey { get; set; }
    public Guid ProductId { get; set; }
    public Product Product { get; set; } = null!;
    public int Days { get; set; }
    public DateTimeOffset CreatedAt { get; set; }
    public DateTimeOffset RedeemBefore { get; set; }
    public DateTimeOffset? RevokedAt { get; set; }
    public DateTimeOffset? RedeemedAt { get; set; }
    public Guid? RedeemedBy { get; set; }
    public Guid? EntitlementId { get; set; }
}
