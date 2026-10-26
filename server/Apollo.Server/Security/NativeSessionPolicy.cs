using System.Security.Claims;
using OpenIddict.Abstractions;

namespace Apollo.Server.Security;

// Remembering authentication never grants a product entitlement or extends a lease.
public static class NativeSessionPolicy
{
    public const string ProfileParameter = "apollo_profile";
    public const string LifetimeParameter = "apollo_session_days";
    public const string ModeClaim = "apollo_session";
    public const string ProfileClaim = "apollo_profile";
    public const string IpClaim = "apollo_ip";
    public const long LifetimeSeconds = 7 * 24 * 60 * 60;
    public const long LegacyLifetimeSeconds = 24 * 60 * 60;
    // The signed mode preserves the deadline of credentials issued before the
    // upgrade. Refresh request parameters cannot change this signed choice.
    private static long Duration(ClaimsPrincipal principal) => principal.FindFirstValue(ModeClaim) switch
    {
        "1" => LegacyLifetimeSeconds,
        "2" => LifetimeSeconds,
        _ => 0
    };
    public static bool Bound(ClaimsPrincipal principal) => principal.HasClaim(c => c.Type == ModeClaim);
    private static string? Ip(HttpContext http)
    {
        var address = http.Connection.RemoteIpAddress;
        if (address is null) return null;
        if (address.IsIPv4MappedToIPv6) address = address.MapToIPv4();
        return DeviceProof.Digest("apollo-session-ip-v1\n" + address);
    }
    public static long Expires(ClaimsPrincipal principal)
    {
        var duration = Duration(principal);
        return duration > 0 && long.TryParse(principal.FindFirstValue("auth_time"), out var at) && at > 0 && at < long.MaxValue - duration ? at + duration : 0;
    }
    public static bool Valid(HttpContext http, ClaimsPrincipal principal, DateTimeOffset now)
    {
        var expiry = Expires(principal);
        return Duration(principal) > 0 && expiry > now.ToUnixTimeSeconds() &&
            expiry - Duration(principal) <= now.ToUnixTimeSeconds() + 30 &&
            DeviceProof.IsDigest(principal.FindFirstValue(ProfileClaim)) &&
            DeviceProof.IsDigest(principal.FindFirstValue("dkey")) &&
            Ip(http) is { } ip && principal.FindFirstValue(IpClaim) == ip;
    }
    public static bool Bind(HttpContext http, ClaimsPrincipal principal, string profile, string device, DateTimeOffset now, string? requestedDays = null)
    {
        if (requestedDays is not (null or "1" or "7")) return false;
        if (!DeviceProof.IsDigest(profile) || !DeviceProof.IsDigest(device) || device != principal.FindFirstValue("dkey") || Ip(http) is not { } ip) return false;
        // Only an interactive, recent login can establish a new fixed window.
        try { DeviceProof.RequireRecentLogin(principal, now); } catch (ApiFault) { return false; }
        principal.SetClaim(ModeClaim, requestedDays == "7" ? "2" : "1").SetClaim(ProfileClaim, profile).SetClaim(IpClaim, ip);
        principal.SetDestinations(_ => [OpenIddictConstants.Destinations.AccessToken]);
        return Valid(http, principal, now);
    }
    public static object? Description(HttpContext http, DateTimeOffset now) => Valid(http, http.User, now)
        ? new { version = 1, authenticatedAt = Expires(http.User) - Duration(http.User), expiresAt = Expires(http.User), serverTime = now.ToUnixTimeSeconds(), profileDigest = http.User.FindFirstValue(ProfileClaim) }
        : null;
}
