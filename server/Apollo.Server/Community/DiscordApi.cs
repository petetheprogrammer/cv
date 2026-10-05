using System.Globalization;
using System.Net;
using System.Net.Http.Headers;
using System.Text.Json;

namespace Apollo.Server.Community;

public sealed record DiscordResult(bool Success, string Status, TimeSpan RetryAfter);

// A single shared, bounded REST client. No gateway, message-content intent, member
// enumeration, user tokens, role-array replacement, kicks, or bans are needed.
public sealed class DiscordApi(HttpClient http, DiscordOptions options, TimeProvider clock) : IDisposable
{
    private readonly SemaphoreSlim gate = new(1, 1);
    private DateTimeOffset blockedUntil;
    private const ulong SafePermissions = (1UL << 6) | (1UL << 10) | (1UL << 11) | (1UL << 14)
        | (1UL << 15) | (1UL << 16) | (1UL << 18) | (1UL << 20) | (1UL << 21)
        | (1UL << 25) | (1UL << 31) | (1UL << 38);

    public async Task<DiscordResult> Reconcile(string guild, string user, string role, bool desired, CancellationToken ct)
    {
        if (!options.Enabled || !DiscordOptions.Snowflake(guild) || !DiscordOptions.Snowflake(user)
            || !DiscordOptions.Snowflake(role) || guild == role) return new(false, "configuration_error", TimeSpan.FromMinutes(5));
        await gate.WaitAsync(ct);
        try
        {
            if (blockedUntil > clock.GetUtcNow()) return new(false, "rate_limited", blockedUntil - clock.GetUtcNow());
            using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ct);
            deadline.CancelAfter(TimeSpan.FromSeconds(15));
            var roles = await Send(HttpMethod.Get, $"guilds/{guild}/roles", deadline.Token);
            if (roles.Failure is not null) return roles.Failure;
            if (roles.Body.ValueKind != JsonValueKind.Array) return Invalid();
            var target = roles.Body.EnumerateArray().FirstOrDefault(x => x.GetProperty("id").GetString() == role);
            if (target.ValueKind == JsonValueKind.Undefined)
                return desired ? new(false, "configuration_error", TimeSpan.FromMinutes(5)) : new(true, "role_removed", TimeSpan.Zero);
            if (desired && (target.GetProperty("managed").GetBoolean()
                || !ulong.TryParse(target.GetProperty("permissions").GetString(), out var permissions)
                || (permissions & ~SafePermissions) != 0))
                return new(false, "unsafe_subscriber_role", TimeSpan.FromMinutes(5));

            var member = await Send(HttpMethod.Get, $"guilds/{guild}/members/{user}", deadline.Token);
            if (member.UnknownMember) return new(!desired, "join_server", TimeSpan.FromMinutes(1));
            if (member.Failure is not null) return member.Failure;
            var assigned = member.Body.GetProperty("roles").EnumerateArray().Any(x => x.GetString() == role);
            // Assigning a role can bypass Discord membership screening. Never do that.
            if (desired && member.Body.TryGetProperty("pending", out var pending) && pending.GetBoolean())
                return new(false, "accept_server_rules", TimeSpan.FromMinutes(1));
            if (assigned != desired)
            {
                var change = await Send(desired ? HttpMethod.Put : HttpMethod.Delete,
                    $"guilds/{guild}/members/{user}/roles/{role}", deadline.Token);
                if (change.UnknownMember) return new(!desired, "join_server", TimeSpan.FromMinutes(1));
                if (change.Failure is not null) return change.Failure;
            }
            return new(true, desired ? "subscriber" : "not_subscribed", TimeSpan.Zero);
        }
        catch (Exception e) when (e is HttpRequestException or OperationCanceledException or JsonException or InvalidOperationException or KeyNotFoundException or FormatException)
        {
            // Do not log provider bodies, requests, headers, tokens, or exception text.
            ct.ThrowIfCancellationRequested();
            return new(false, "discord_unavailable", TimeSpan.FromMinutes(1));
        }
        finally { gate.Release(); }
    }

    private sealed record Reply(JsonElement Body, DiscordResult? Failure = null, bool UnknownMember = false);
    private static DiscordResult Invalid() => new(false, "discord_unavailable", TimeSpan.FromMinutes(1));
    private async Task<Reply> Send(HttpMethod method, string path, CancellationToken ct)
    {
        if (blockedUntil > clock.GetUtcNow()) return new(default, new(false, "rate_limited", blockedUntil - clock.GetUtcNow()));
        using var request = new HttpRequestMessage(method, "https://discord.com/api/v10/" + path);
        request.Headers.Authorization = new AuthenticationHeaderValue("Bot", options.BotToken);
        request.Headers.UserAgent.ParseAdd("DiscordBot (https://sleetvision.com, 0.1)");
        if (method != HttpMethod.Get) request.Headers.Add("X-Audit-Log-Reason", "SleetVision subscriber access reconciliation");
        using var response = await http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, ct);
        // Bound responses, including errors. Never retain the raw response in the database/logs.
        await response.Content.LoadIntoBufferAsync(256 * 1024, ct);
        var bytes = await response.Content.ReadAsByteArrayAsync(ct);
        var body = bytes.Length == 0 ? default : JsonSerializer.Deserialize<JsonElement>(bytes);
        var delay = TimeSpan.FromMinutes(1);
        if (response.StatusCode == HttpStatusCode.TooManyRequests)
        {
            if (body.TryGetProperty("retry_after", out var retry) && retry.TryGetDouble(out var seconds)
                && double.IsFinite(seconds) && seconds > 0 && seconds <= 7 * 86400) delay = TimeSpan.FromSeconds(seconds);
            var header = response.Headers.RetryAfter;
            if (header?.Delta is { } delta && delta > delay) delay = delta;
            if (header?.Date is { } date && date - clock.GetUtcNow() > delay) delay = date - clock.GetUtcNow();
            blockedUntil = clock.GetUtcNow().Add(delay).AddSeconds(1);
            return new(default, new(false, "rate_limited", blockedUntil - clock.GetUtcNow()));
        }
        if (response.Headers.TryGetValues("X-RateLimit-Remaining", out var remaining) && remaining.FirstOrDefault() == "0"
            && response.Headers.TryGetValues("X-RateLimit-Reset-After", out var reset)
            && double.TryParse(reset.FirstOrDefault(), NumberStyles.Float, CultureInfo.InvariantCulture, out var after)
            && double.IsFinite(after) && after > 0 && after <= 7 * 86400)
            blockedUntil = clock.GetUtcNow().AddSeconds(after + 1);
        if (response.StatusCode == HttpStatusCode.NotFound && body.TryGetProperty("code", out var code)
            && code.TryGetInt32(out var number) && number is 10007 or 10013) return new(default, UnknownMember: true);
        if (!response.IsSuccessStatusCode) return new(default, new(false,
            response.StatusCode is HttpStatusCode.Forbidden or HttpStatusCode.Unauthorized ? "bot_permissions" : "discord_unavailable", delay));
        return new(body);
    }

    public void Dispose() { http.Dispose(); gate.Dispose(); }
}
