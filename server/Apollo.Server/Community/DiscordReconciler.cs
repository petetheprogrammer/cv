using Apollo.Server.Data;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Community;

public sealed class DiscordReconciler(ApolloDbContext db, DiscordOptions options, CommunityAccess access, DiscordApi api, TimeProvider clock)
{
    public async Task<bool> ProcessNext(CancellationToken ct = default)
    {
        if (!options.Enabled) return false;
        await using var tx = await db.Database.BeginTransactionAsync(ct);
        // Per-link locking serializes worker replicas with unlink/relink. No licensing,
        // device or account lock is held over network I/O. Calls have a 15-second deadline.
        var due = await db.DiscordLinks.FromSqlInterpolated($"""
            SELECT * FROM "DiscordLinks" WHERE "NextAttemptAt" <= {clock.GetUtcNow()}
            ORDER BY "NextAttemptAt" LIMIT 1 FOR UPDATE SKIP LOCKED
            """).ToListAsync(ct);
        var link = due.SingleOrDefault();
        if (link is null) return false;
        var targetChanged = link.GuildId != options.GuildId || link.RoleId != options.SubscriberRoleId;
        var desired = !targetChanged && link.DisconnectRequestedAt == null && await access.IsPaid(link.AccountId, ct);
        var result = await api.Reconcile(link.GuildId, link.DiscordUserId, link.RoleId, desired, ct);
        if (result.Success && (link.DisconnectRequestedAt != null || targetChanged))
            db.DiscordLinks.Remove(link); // Delete identity only AFTER confirmed role cleanup.
        else
        {
            link.Status = result.Status;
            link.LastCheckedAt = clock.GetUtcNow();
            link.Failures = result.Success ? 0 : Math.Min(link.Failures + 1, 10);
            var delay = result.Success ? TimeSpan.FromMinutes(1) : TimeSpan.FromSeconds(Math.Min(3600, 15 * Math.Pow(2, link.Failures)));
            if (result.Status is "join_server" or "accept_server_rules") delay = TimeSpan.FromMinutes(1);
            if (result.RetryAfter > delay) delay = result.RetryAfter;
            link.NextAttemptAt = clock.GetUtcNow().Add(delay);
        }
        await db.SaveChangesAsync(ct);
        await tx.CommitAsync(ct);
        return true;
    }
}

public sealed class DiscordWorker(IServiceScopeFactory scopes, DiscordOptions options, ILogger<DiscordWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!options.Enabled) return;
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                for (var n = 0; n < 10; n++)
                {
                    using var scope = scopes.CreateScope();
                    if (!await scope.ServiceProvider.GetRequiredService<DiscordReconciler>().ProcessNext(stoppingToken)) break;
                }
                using var cleanup = scopes.CreateScope();
                var db = cleanup.ServiceProvider.GetRequiredService<ApolloDbContext>();
                var now = cleanup.ServiceProvider.GetRequiredService<TimeProvider>().GetUtcNow();
                await db.DiscordLinkAttempts.Where(x => x.ExpiresAt <= now).ExecuteDeleteAsync(stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested) { break; }
            catch (Exception) { logger.LogWarning("Discord reconciliation delayed; check database availability and community status. No license state was changed."); }
            try { await Task.Delay(TimeSpan.FromSeconds(5), stoppingToken); }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested) { break; }
        }
    }
}
