using System.Net;
using Microsoft.AspNetCore.HttpOverrides;

namespace Apollo.Server.Security;

// Public ingress and local administration use separate sockets. Host headers or
// forged forwarding headers must never turn an ingress request into an admin one.
public sealed class PublicHosting
{
    public bool Enabled { get; set; }
    public int IngressPort { get; set; } = 7444;
    public string Host { get; set; } = "";
    public bool RequireVerifiedEmail { get; set; }
    public bool RequireOwnerMfa { get; set; }

    public void Validate(SecurityOptions security)
    {
        if (!Enabled) return;
        if (IngressPort is < 1024 or > 65535 || IngressPort == 7443 ||
            Uri.CheckHostName(Host) != UriHostNameType.Dns || Host.Contains('*') || Host.Equals("localhost", StringComparison.OrdinalIgnoreCase) ||
            security.Issuer != $"https://{Host}/" || !RequireVerifiedEmail || !RequireOwnerMfa)
            throw new InvalidOperationException("Public hosting requires an exact HTTPS issuer, separate ingress port, verified email and owner MFA.");
    }

    public void ValidateListeners(IConfiguration configuration)
    {
        if (!Enabled) return;
        var urls = configuration.GetSection("Kestrel:Endpoints").GetChildren().Select(x => x["Url"]).ToArray();
        if (urls.Length != 2 || !urls.Contains("https://127.0.0.1:7443", StringComparer.Ordinal) ||
            !urls.Contains($"https://127.0.0.1:{IngressPort}", StringComparer.Ordinal))
            throw new InvalidOperationException("Public hosting requires exactly two loopback HTTPS endpoints: admin and ingress.");
    }

    public static bool IsIngress(HttpContext http) => http.Items.ContainsKey(typeof(PublicHosting));
    public static ForwardedHeadersOptions Forwarding()
    {
        var options = new ForwardedHeadersOptions
        {
            ForwardedHeaders = ForwardedHeaders.XForwardedFor | ForwardedHeaders.XForwardedProto,
            ForwardLimit = 1,
            RequireHeaderSymmetry = true
        };
        options.KnownIPNetworks.Clear(); options.KnownProxies.Clear();
        options.KnownProxies.Add(IPAddress.Loopback);
        options.KnownProxies.Add(IPAddress.IPv6Loopback);
        return options;
    }

    public bool Accept(HttpContext http)
    {
        if (!Enabled) return true;
        var ingress = http.Connection.LocalPort == IngressPort;
        if (http.Connection.RemoteIpAddress is not { } peer || !IPAddress.IsLoopback(peer)) return false;
        if (ingress)
        {
            http.Items[typeof(PublicHosting)] = true;
            if (!string.Equals(http.Request.Host.Value, Host, StringComparison.OrdinalIgnoreCase) || !http.Request.IsHttps) return false;
            // Deny before routing, case-insensitively, including all descendant actions.
            // An allowlist prevents newly added controllers from becoming public implicitly.
            var path = http.Request.Path;
            return path.StartsWithSegments("/account", StringComparison.OrdinalIgnoreCase)
                || path.StartsWithSegments("/connect", StringComparison.OrdinalIgnoreCase)
                || path.StartsWithSegments("/api", StringComparison.OrdinalIgnoreCase)
                || path.StartsWithSegments("/support", StringComparison.OrdinalIgnoreCase)
                || path.StartsWithSegments("/community", StringComparison.OrdinalIgnoreCase)
                || path.StartsWithSegments("/.well-known", StringComparison.OrdinalIgnoreCase)
                || path.Equals(new PathString("/site.css"))
                || path.Equals(new PathString("/native-signin.js"))
                || path.Equals(new PathString("/account-forms.js"));
        }
        // Public hostname on the local/admin socket is not an alternative route.
        return http.Connection.LocalPort == 7443 && http.Request.IsHttps &&
            http.Request.Host.Host is "localhost" or "127.0.0.1";
    }
}
