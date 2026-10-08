using System.Net.Http.Headers;
using System.Net.Mail;
using System.Text.Json;
using Apollo.Server.Data;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Security;

public sealed class AccountMailOptions
{
    public bool Enabled { get; set; }
    public string ApiKey { get; set; } = "";
    public string From { get; set; } = "";
    public int DailyLimit { get; set; } = 90;
    public void Validate()
    {
        if (DailyLimit is < 1 or > 90 || Enabled && (ApiKey.Length < 10 || !MailAddress.TryCreate(From, out _)))
            throw new InvalidOperationException("Configure a protected mail credential, verified sender and bounded daily quota.");
    }
}

public sealed class AccountMailEntry
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid AccountId { get; set; }
    public string Kind { get; set; } = "";
    public string ProtectedMessage { get; set; } = "";
    public DateTimeOffset CreatedAt { get; set; }
    public DateTimeOffset NextAttempt { get; set; }
    public DateTimeOffset? SentAt { get; set; }
    public int Attempts { get; set; }
}
public sealed record AccountMailMessage(string To, string Subject, string Text);
public enum AccountMailQueueResult { Queued, RecentlyRequested, Unavailable }

public sealed class AccountMail(ApolloDbContext db, IDataProtectionProvider protection, AccountMailOptions options, TimeProvider clock)
{
    public const string Purpose = "Apollo.AccountMail.v1";
    public async Task<AccountMailQueueResult> Queue(AuthUser user, string kind, string link)
    {
        if (!options.Enabled) return AccountMailQueueResult.Unavailable;
        var now = clock.GetUtcNow();
        // Persisted global lock/quota also bounds distributed sign-up mail abuse.
        await using var tx = await db.Database.BeginTransactionAsync();
        await db.Database.ExecuteSqlRawAsync("SELECT pg_advisory_xact_lock(710204911)");
        if (await db.AccountMailEntries.AnyAsync(x => x.AccountId == user.Id && x.CreatedAt > now.AddMinutes(-2)))
            return AccountMailQueueResult.RecentlyRequested;
        if (await db.AccountMailEntries.CountAsync(x => x.CreatedAt > now.AddDays(-1)) >= options.DailyLimit)
            return AccountMailQueueResult.Unavailable;
        var message = new AccountMailMessage(user.Email!, kind == "confirm" ? "Verify your SleetVision email" : "Reset your SleetVision password",
            $"Use this link within one hour: {link}\n\nIf you did not request this, ignore this message. Never share this link or your password.");
        db.AccountMailEntries.Add(new() { AccountId = user.Id, Kind = kind, CreatedAt = now, NextAttempt = now,
            ProtectedMessage = protection.CreateProtector(Purpose).Protect(JsonSerializer.Serialize(message)) });
        await db.SaveChangesAsync(); await tx.CommitAsync();
        return AccountMailQueueResult.Queued;
    }
}

public sealed class AccountMailDispatcher(ApolloDbContext db, IDataProtectionProvider protection, AccountMailOptions options,
    TimeProvider clock, HttpClient client)
{
    public async Task Dispatch(CancellationToken ct)
    {
        if (!options.Enabled) return;
        var now = clock.GetUtcNow();
        await using var tx = await db.Database.BeginTransactionAsync(ct);
        // Expired token payloads are erased even when delivery never succeeded.
        await db.AccountMailEntries.Where(x => x.CreatedAt < now.AddDays(-2)).ExecuteDeleteAsync(ct);
        await db.AccountMailEntries.Where(x => x.CreatedAt < now.AddHours(-1) && x.ProtectedMessage != "")
            .ExecuteUpdateAsync(s => s.SetProperty(x => x.ProtectedMessage, ""), ct);
        var entry = await db.AccountMailEntries.FromSqlInterpolated($"SELECT * FROM \"AccountMailEntries\" WHERE \"SentAt\" IS NULL AND \"ProtectedMessage\" <> '' AND \"Attempts\" < 6 AND \"NextAttempt\" <= {now} ORDER BY \"CreatedAt\" LIMIT 1 FOR UPDATE SKIP LOCKED").SingleOrDefaultAsync(ct);
        if (entry == null) { await tx.CommitAsync(ct); return; }
        entry.Attempts++; entry.NextAttempt = now.AddMinutes(Math.Min(30, Math.Pow(2, entry.Attempts)));
        try
        {
            var message = JsonSerializer.Deserialize<AccountMailMessage>(protection.CreateProtector(AccountMail.Purpose).Unprotect(entry.ProtectedMessage))!;
            using var request = new HttpRequestMessage(HttpMethod.Post, "https://api.resend.com/emails");
            request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", options.ApiKey);
            request.Headers.Add("Idempotency-Key", "apollo-account-" + entry.Id);
            request.Content = JsonContent.Create(new { from = options.From, to = new[] { message.To }, subject = message.Subject, text = message.Text });
            using var response = await client.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, ct);
            // Never log response bodies, recipient, reset tokens or credentials.
            if (response.IsSuccessStatusCode) { entry.SentAt = now; entry.ProtectedMessage = ""; }
        }
        catch (Exception e) when (e is HttpRequestException or TaskCanceledException or System.Security.Cryptography.CryptographicException or JsonException) { }
        await db.SaveChangesAsync(ct); await tx.CommitAsync(ct);
    }
}

public sealed class AccountMailWorker(IServiceScopeFactory scopes, AccountMailOptions options, ILogger<AccountMailWorker> log) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!options.Enabled) return;
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                using var scope = scopes.CreateScope();
                await scope.ServiceProvider.GetRequiredService<AccountMailDispatcher>().Dispatch(stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested) { break; }
            catch { log.LogWarning("Account mail queue temporarily unavailable; retrying."); }
            try { await Task.Delay(TimeSpan.FromSeconds(10), stoppingToken); }
            catch (OperationCanceledException) { break; }
        }
    }
}
