using System.Text.Json;
using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Diagnostics;

public sealed record TicketRequest(string Subject, string Message);
public sealed record AcceptProfile(string PolicyVersion);

public sealed class SupportService(ApolloDbContext db, DeviceProof proof, SecurityOptions options, TimeProvider clock)
{
    public Task<object> Upload(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "profile", operation, async account =>
    {
        if (account.DiagnosticsAcceptedAt is null || account.DiagnosticsPolicyVersion != ProfilePolicy.Version) throw new ApiFault(403, "sharing_disabled");
        var now = clock.GetUtcNow();
        var p = ProfilePolicy.Validate(DeviceProof.Read<TechnicalProfile>(operation.Payload), now);
        var device = await db.DeviceRegistrations.SingleOrDefaultAsync(x => x.Id == p.DeviceId && x.AccountId == account.Id && x.KeyThumbprint == DeviceProof.KeyClaim(http.User) && x.RevokedAt == null)
            ?? throw new ApiFault(403, "wrong_device");
        if (await db.AdminAuditEvents.CountAsync(x => x.ActorAccountId == account.Id && x.Action == "diagnostics.upload" && x.OccurredAt > now.AddDays(-1)) >= options.ReportLimitPerDay)
            throw new ApiFault(429, "profile_daily_limit");
        var report = new DiagnosticReport { AccountId = account.Id, DeviceId = p.DeviceId, CollectedAt = p.CollectedAt, ReceivedAt = now,
            DeleteAfter = now.AddDays(options.RetentionDays), Gpu = p.Gpu, Driver = p.GpuDriver, WindowsBuild = p.WindowsBuild,
            ApolloVersion = p.ApolloVersion, Script = p.ScriptId, ObservedIp = http.Connection.RemoteIpAddress?.ToString() ?? "unknown",
            ProfileJson = JsonSerializer.Serialize(p, DeviceProof.Json) };
        db.DiagnosticReports.Add(report);
        // Older desktop builds still report versions through diagnostics.
        device.ApolloVersion = p.ApolloVersion;
        device.VersionReportedAt = now;
        db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = account.Id, Action = "diagnostics.upload", SubjectType = "report", SubjectId = report.Id.ToString(), OccurredAt = now });
        return new { report.Id, report.CollectedAt, report.DeleteAfter };
    });

    public Task<object> Ticket(HttpContext http, SignedOperation operation) => proof.Execute<object>(http, "ticket", operation, async account =>
    {
        var device = await db.DeviceRegistrations.SingleAsync(x => x.AccountId == account.Id && x.KeyThumbprint == DeviceProof.KeyClaim(http.User));
        return await CreateTicket(account.Id, DeviceProof.Read<TicketRequest>(operation.Payload), device.Id);
    });

    public async Task<SupportTicket> CreateTicket(Guid accountId, TicketRequest request, Guid? deviceId = null)
    {
        var now = clock.GetUtcNow();
        if (await db.SupportTickets.CountAsync(x => x.AccountId == accountId && x.CreatedAt > now.AddDays(-1)) >= 10) throw new ApiFault(429, "ticket_daily_limit");
        var subject = ProfilePolicy.Sanitize(request.Subject, 160);
        var message = ProfilePolicy.Sanitize(request.Message, 4000);
        if (string.IsNullOrWhiteSpace(subject) || string.IsNullOrWhiteSpace(message)) throw new ApiFault(400, "ticket_text_required");
        var latest = await db.DiagnosticReports.Where(x => x.AccountId == accountId && (deviceId == null || x.DeviceId == deviceId) && x.DeleteAfter > now).OrderByDescending(x => x.CollectedAt).FirstOrDefaultAsync();
        var ticket = new SupportTicket { AccountId = accountId, Subject = subject, Message = message, ReportId = latest?.Id, CreatedAt = now };
        db.SupportTickets.Add(ticket);
        return ticket;
    }

    public Task<object> Sharing(HttpContext http, SignedOperation operation, string purpose) => proof.Execute<object>(http, purpose, operation, async account =>
    {
        var now = clock.GetUtcNow();
        if (purpose == "accept-sharing")
        {
            if (DeviceProof.Read<AcceptProfile>(operation.Payload).PolicyVersion != ProfilePolicy.Version) throw new ApiFault(400, "policy_version_required");
            account.DiagnosticsAcceptedAt = now;
            account.DiagnosticsPolicyVersion = ProfilePolicy.Version;
        }
        else
        {
            // Either action revokes future sharing before deleting existing reports. Account
            // row lock also serializes in-flight uploads so they cannot recreate deleted data.
            account.DiagnosticsAcceptedAt = null;
            await db.DiagnosticReports.Where(x => x.AccountId == account.Id).ExecuteDeleteAsync();
            await ActivityService.Delete(db, account.Id);
        }
        db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = account.Id, Action = purpose, SubjectType = "account", SubjectId = account.Id.ToString(), OccurredAt = now });
        return new { sharingEnabled = account.DiagnosticsAcceptedAt is not null };
    });
}

public sealed class RetentionWorker(IServiceScopeFactory scopes, TimeProvider clock, ILogger<RetentionWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stop)
    {
        using var timer = new PeriodicTimer(TimeSpan.FromHours(1), clock);
        do
        {
            try
            {
                using var scope = scopes.CreateScope();
                await Purge(scope.ServiceProvider.GetRequiredService<ApolloDbContext>(), clock.GetUtcNow(), stop);
            }
            catch (OperationCanceledException) when (stop.IsCancellationRequested) { return; }
            catch { logger.LogWarning("RETENTION_RETRY: diagnostics cleanup will retry."); }
        } while (await timer.WaitForNextTickAsync(stop));
    }
    public static async Task Purge(ApolloDbContext db, DateTimeOffset now, CancellationToken stop = default)
    {
        await db.DiagnosticReports.Where(x => x.DeleteAfter <= now).ExecuteDeleteAsync(stop);
        await db.DeviceChallenges.Where(x => x.ExpiresAt < now.AddHours(-1)).ExecuteDeleteAsync(stop);
        await db.RunLeases.Where(x => x.ExpiresAt < now.AddDays(-1)).ExecuteDeleteAsync(stop);
    }
}
