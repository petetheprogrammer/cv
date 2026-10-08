using System.Security.Cryptography;
using System.Text;
using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Npgsql;

namespace Apollo.Server.Community;

public sealed class DiscordLinkService(ApolloDbContext db, DiscordOptions options, TimeProvider clock)
{
    private static string Digest(string nonce) => Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(nonce)));

    public async Task<string> Begin(Guid accountId)
    {
        var nonce = Convert.ToHexStringLower(RandomNumberGenerator.GetBytes(32));
        var digest = Digest(nonce);
        var expiry = clock.GetUtcNow().AddMinutes(5);
        await db.Database.ExecuteSqlInterpolatedAsync($"""
            INSERT INTO "DiscordLinkAttempts" ("AccountId", "NonceDigest", "ExpiresAt") VALUES ({accountId}, {digest}, {expiry})
            ON CONFLICT ("AccountId") DO UPDATE SET "NonceDigest" = EXCLUDED."NonceDigest", "ExpiresAt" = EXCLUDED."ExpiresAt"
            """);
        return nonce;
    }

    public async Task<bool> Complete(Guid accountId, string nonce, string discordId)
    {
        if (!options.Enabled || !DiscordOptions.Snowflake(discordId) || nonce.Length != 64) return false;
        await using var tx = await db.Database.BeginTransactionAsync();
        var consumed = await db.DiscordLinkAttempts.Where(x => x.AccountId == accountId && x.NonceDigest == Digest(nonce)
            && x.ExpiresAt > clock.GetUtcNow()).ExecuteDeleteAsync();
        if (consumed != 1) return false;
        if (!await db.Accounts.AnyAsync(x => x.Id == accountId && x.DisabledAt == null)) return false;
        var link = await db.DiscordLinks.FromSqlInterpolated($"SELECT * FROM \"DiscordLinks\" WHERE \"AccountId\" = {accountId} FOR UPDATE").SingleOrDefaultAsync();
        if (link is not null && (link.DiscordUserId != discordId || link.DisconnectRequestedAt != null
            || link.GuildId != options.GuildId || link.RoleId != options.SubscriberRoleId))
        {
            await tx.CommitAsync();
            return false; // Explicitly disconnect and finish role cleanup before relinking.
        }
        if (link is null)
        {
            link = new DiscordLink { AccountId = accountId, DiscordUserId = discordId, GuildId = options.GuildId,
                RoleId = options.SubscriberRoleId, LinkedAt = clock.GetUtcNow() };
            db.DiscordLinks.Add(link);
        }
        link.NextAttemptAt = clock.GetUtcNow();
        link.Status = "queued";
        Audit(accountId, "discord.link");
        try { await db.SaveChangesAsync(); await tx.CommitAsync(); return true; }
        catch (DbUpdateException ex) when (ex.InnerException is PostgresException { SqlState: PostgresErrorCodes.UniqueViolation })
        {
            // Concurrent accounts cannot claim the same Discord ID. No provider detail leaks.
            await tx.RollbackAsync();
            db.ChangeTracker.Clear();
            return false;
        }
    }

    public async Task Disconnect(Guid accountId)
    {
        await using var tx = await db.Database.BeginTransactionAsync();
        await db.DiscordLinkAttempts.Where(x => x.AccountId == accountId).ExecuteDeleteAsync();
        var link = await db.DiscordLinks.FromSqlInterpolated($"SELECT * FROM \"DiscordLinks\" WHERE \"AccountId\" = {accountId} FOR UPDATE").SingleOrDefaultAsync();
        if (link is not null)
        {
            link.DisconnectRequestedAt = clock.GetUtcNow();
            link.NextAttemptAt = clock.GetUtcNow();
            link.Status = "disconnect_pending";
            Audit(accountId, "discord.disconnect_requested");
            await db.SaveChangesAsync();
        }
        await tx.CommitAsync();
    }

    private void Audit(Guid id, string action) => db.AdminAuditEvents.Add(new AdminAuditEvent
        { ActorAccountId = id, Action = action, SubjectType = "account", SubjectId = id.ToString(), OccurredAt = clock.GetUtcNow() });
}
