namespace Apollo.Server.Diagnostics;

// Bounded, ephemeral operational evidence. No URLs, query strings, IPs, accounts,
// bodies, cookies, authorization values or exception messages are retained.
public sealed class NativeSignInChecks(TimeProvider clock)
{
    public sealed record Entry(DateTimeOffset At, string Reference, string Stage, int Status);
    private readonly Queue<Entry> entries = new();
    private readonly object gate = new();
    private void Prune()
    {
        var cutoff = clock.GetUtcNow().AddMinutes(-20);
        while (entries.TryPeek(out var first) && (first.At < cutoff || entries.Count > 128)) entries.Dequeue();
    }
    public void Record(HttpContext http)
        => Record(http.Request.Method, http.Request.Path.Value, http.Request.Headers["X-Apollo-SignIn-Reference"].ToString(), http.Response.StatusCode);
    public void Record(string method, string? path, string reference, int status)
    {
        var stage = (method, path) switch {
            ("POST", "/connect/token") => "token",
            ("POST", "/api/devices/challenge") => "challenge",
            ("POST", "/api/devices/register") => "registration",
            ("GET", "/api/account") => "account",
            _ => null
        };
        // A random, non-authorizing client reference is explicitly not identity.
        if (stage == null || reference.Length != 32 || reference.Any(c => !char.IsAsciiHexDigit(c))) return;
        lock (gate) {
            entries.Enqueue(new(clock.GetUtcNow(), reference.ToLowerInvariant(), stage, Math.Clamp(status, 100, 599)));
            Prune();
        }
    }
    public Entry[] Snapshot() { lock (gate) { Prune(); return entries.Reverse().ToArray(); } }
}
