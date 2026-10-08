using System.Net;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.HttpOverrides;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Options;
using Microsoft.Extensions.Configuration;
using Xunit;
namespace Apollo.Server.Tests;
public sealed class PublicHostingTests
{
    private readonly PublicHosting options = new() { Enabled=true, Host="api.example.test", RequireVerifiedEmail=true, RequireOwnerMfa=true };
    [Theory]
    [InlineData(7444,"api.example.test","/owner",false)]
    [InlineData(7444,"api.example.test","/OWNER/keys",false)]
    [InlineData(7444,"api.example.test","/owner/users",false)]
    [InlineData(7444,"api.example.test","/owner/sign-in-checks",false)]
    [InlineData(7444,"api.example.test","/owner/users/11111111-1111-1111-1111-111111111111",false)]
    [InlineData(7444,"localhost:7443","/owner",false)]
    [InlineData(7444,"attacker.example","/account/login",false)]
    [InlineData(7444,"api.example.test","/unknown-new-controller",false)]
    [InlineData(7444,"api.example.test","/account/login",true)]
    [InlineData(7444,"api.example.test","/native-signin.js",true)]
    [InlineData(7444,"api.example.test","/account-forms.js",true)]
    [InlineData(7444,"api.example.test","/account-forms.js/extra",false)]
    [InlineData(7444,"attacker.example","/account-forms.js",false)]
    [InlineData(7444,"api.example.test","/native-signin.js/extra",false)]
    [InlineData(7444,"attacker.example","/native-signin.js",false)]
    [InlineData(7444,"api.example.test","/connect/token",true)]
    [InlineData(7444,"api.example.test","/api/keys/redeem",true)]
    [InlineData(7444,"api.example.test","/health/ready",false)]
    [InlineData(7443,"localhost:7443","/owner",true)]
    [InlineData(7443,"api.example.test","/owner",false)]
    public void Socket_and_host_boundary_cannot_be_changed_by_forwarded_headers(int port,string host,string path,bool expected)
    {
        var http=new DefaultHttpContext(); http.Connection.RemoteIpAddress=IPAddress.Loopback;http.Connection.LocalPort=port;
        http.Request.Scheme="https";http.Request.Host=new(host);http.Request.Path=path;
        http.Request.Headers["X-Forwarded-Host"]="localhost:7443";http.Request.Headers["X-Forwarded-For"]="127.0.0.1";
        Assert.Equal(expected,options.Accept(http));
    }
    [Fact] public void Non_loopback_peer_and_plain_http_are_rejected()
    {
        var http=new DefaultHttpContext();http.Connection.LocalPort=7444;http.Request.Host=new("api.example.test");http.Request.Path="/account/login";
        http.Connection.RemoteIpAddress=IPAddress.Parse("192.0.2.1");http.Request.Scheme="https";Assert.False(options.Accept(http));
        http.Connection.RemoteIpAddress=IPAddress.Loopback;http.Request.Scheme="http";Assert.False(options.Accept(http));
    }
    [Fact] public void Public_settings_require_email_mfa_and_matching_issuer()
    {
        var security=new SecurityOptions { Issuer="https://api.example.test/" };options.Validate(security);
        options.RequireOwnerMfa=false;Assert.Throws<InvalidOperationException>(()=>options.Validate(security));options.RequireOwnerMfa=true;
        options.RequireVerifiedEmail=false;Assert.Throws<InvalidOperationException>(()=>options.Validate(security));options.RequireVerifiedEmail=true;
        options.IngressPort=7443;Assert.Throws<InvalidOperationException>(()=>options.Validate(security));
    }
    [Fact] public async Task Forwarding_uses_only_trusted_nearest_hop_and_never_changes_host()
    {
        var http=new DefaultHttpContext();http.Connection.RemoteIpAddress=IPAddress.Loopback;http.Connection.LocalPort=7444;
        http.Request.Scheme="https";http.Request.Host=new("api.example.test");http.Request.Path="/connect/token";
        http.Request.Headers["X-Forwarded-For"]="127.0.0.1, 198.51.100.25";
        http.Request.Headers["X-Forwarded-Proto"]="https, https";
        http.Request.Headers["X-Forwarded-Host"]="localhost:7443";
        Assert.True(options.Accept(http));
        var middleware=new ForwardedHeadersMiddleware(_=>Task.CompletedTask,NullLoggerFactory.Instance,Options.Create(PublicHosting.Forwarding()));
        await middleware.Invoke(http);
        Assert.Equal("198.51.100.25",http.Connection.RemoteIpAddress!.ToString());
        Assert.Equal("api.example.test",http.Request.Host.Value);
        Assert.True(PublicHosting.IsIngress(http));
    }
    [Fact] public async Task Untrusted_proxy_cannot_spoof_ip_or_https()
    {
        var http=new DefaultHttpContext();http.Connection.RemoteIpAddress=IPAddress.Parse("192.0.2.10");http.Request.Scheme="http";
        http.Request.Headers["X-Forwarded-For"]="127.0.0.1";http.Request.Headers["X-Forwarded-Proto"]="https";
        var middleware=new ForwardedHeadersMiddleware(_=>Task.CompletedTask,NullLoggerFactory.Instance,Options.Create(PublicHosting.Forwarding()));await middleware.Invoke(http);
        Assert.Equal("192.0.2.10",http.Connection.RemoteIpAddress!.ToString());Assert.Equal("http",http.Request.Scheme);
    }
    [Theory]
    [InlineData("https://0.0.0.0:7444")]
    [InlineData("http://127.0.0.1:7444")]
    [InlineData("https://127.0.0.1:7443")]
    public void Public_listeners_reject_exposure_plaintext_and_admin_socket_reuse(string ingress)
    {
        var config=new ConfigurationBuilder().AddInMemoryCollection(new Dictionary<string,string?>{
            ["Kestrel:Endpoints:Admin:Url"]="https://127.0.0.1:7443",["Kestrel:Endpoints:Ingress:Url"]=ingress}).Build();
        Assert.Throws<InvalidOperationException>(()=>options.ValidateListeners(config));
    }
    [Theory]
    [InlineData("Admin", false)]
    [InlineData("LocalHttp", true)]
    public void Protected_configuration_must_override_the_bundled_listener_name(string adminName, bool accepted)
    {
        // Read the actual shipped default, rather than a replacement in-memory
        // fixture that hides JSON-provider dictionary merging.
        var config = new ConfigurationBuilder()
            .AddJsonFile(Path.Combine(AppContext.BaseDirectory, "appsettings.json"), optional: false)
            .AddInMemoryCollection(new Dictionary<string, string?> {
                [$"Kestrel:Endpoints:{adminName}:Url"] = "https://127.0.0.1:7443",
                ["Kestrel:Endpoints:Ingress:Url"] = "https://127.0.0.1:7444"
            }).Build();
        if (accepted) options.ValidateListeners(config);
        else Assert.Throws<InvalidOperationException>(() => options.ValidateListeners(config));
    }
}
