using System.Security.Claims;
using OpenIddict.Abstractions;

namespace Apollo.Server.Security;

// Remembering authentication never grants a product entitlement or extends a lease.
public static class NativeSessionPolicy
{
    public const string ProfileParameter = "apollo_profile";
    public const string ModeClaim = "apollo_session";
    public const string ProfileClaim = "apollo_profile";
    public const string IpClaim = "apollo_ip";
    public const long LifetimeSeconds = 24 * 60 * 60;
    public static bool Bound(ClaimsPrincipal principal) => principal.HasClaim(c => c.Type == ModeClaim);
    private static string? Ip(HttpContext http)
    {
        var address = http.Connection.RemoteIpAddress;
        if (address is null) return null;
        if (address.IsIPv4MappedToIPv6) address = address.MapToIPv4();
        return DeviceProof.Digest("apollo-session-ip-v1\n" + address);
    }
    public static long Expires(ClaimsPrincipal principal) =>
        long.TryParse(principal.FindFirstValue("auth_time"), out var at) && at > 0 && at < long.MaxValue - LifetimeSeconds ? at + LifetimeSeconds : 0;
    public static bool Valid(HttpContext http, ClaimsPrincipal principal, DateTimeOffset now)
    {
        var expiry = Expires(principal);
        return principal.FindFirstValue(ModeClaim) == "1" && expiry > now.ToUnixTimeSeconds() &&
            expiry - LifetimeSeconds <= now.ToUnixTimeSeconds() + 30 &&
            DeviceProof.IsDigest(principal.FindFirstValue(ProfileClaim)) &&
            DeviceProof.IsDigest(principal.FindFirstValue("dkey")) &&
            Ip(http) is { } ip && principal.FindFirstValue(IpClaim) == ip;
    }
    public static bool Bind(HttpContext http, ClaimsPrincipal principal, string profile, string device, DateTimeOffset now)
    {
        if (!DeviceProof.IsDigest(profile) || !DeviceProof.IsDigest(device) || device != principal.FindFirstValue("dkey") || Ip(http) is not { } ip) return false;
        // Only an interactive, recent login can establish the original 24-hour window.
        try { DeviceProof.RequireRecentLogin(principal, now); } catch (ApiFault) { return false; }
        principal.SetClaim(ModeClaim, "1").SetClaim(ProfileClaim, profile).SetClaim(IpClaim, ip);
        principal.SetDestinations(_ => [OpenIddictConstants.Destinations.AccessToken]);
        return Valid(http, principal, now);
    }
    public static object? Description(HttpContext http, DateTimeOffset now) => Valid(http, http.User, now)
        ? new { version = 1, authenticatedAt = Expires(http.User) - LifetimeSeconds, expiresAt = Expires(http.User), serverTime = now.ToUnixTimeSeconds(), profileDigest = http.User.FindFirstValue(ProfileClaim) }
        : null;
}
