using System.Net;
using System.Net.Http.Json;
using System.Security.Claims;
using System.Security.Cryptography;
using System.Text.Json;
using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.TestHost;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.DependencyInjection;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class NativeSessionPolicyTests
{
    [Fact]
    public void Ipv6_privacy_address_rotation_preserves_network_but_not_deadline_or_other_networks()
    {
        var now=DateTimeOffset.UtcNow;var http=new DefaultHttpContext();
        http.Connection.RemoteIpAddress=IPAddress.Parse("2001:db8:1234:5678:aaaa:bbbb:cccc:1111");
        var principal=new ClaimsPrincipal(new ClaimsIdentity([new Claim("auth_time",now.ToUnixTimeSeconds().ToString()),new Claim("dkey",new string('a',64))]));
        Assert.True(NativeSessionPolicy.Bind(http,principal,new string('b',64),new string('a',64),now,"7"));
        Assert.Equal("2",principal.FindFirst(NativeSessionPolicy.IpBindingClaim)?.Value);
        http.Connection.RemoteIpAddress=IPAddress.Parse("2001:db8:1234:5678:dddd:eeee:ffff:2222");
        Assert.True(NativeSessionPolicy.Valid(http,principal,now.AddDays(6)));
        Assert.Equal(now.ToUnixTimeSeconds()+604800,NativeSessionPolicy.Expires(principal));
        Assert.False(NativeSessionPolicy.Valid(http,principal,now.AddDays(7)));
        http.Connection.RemoteIpAddress=IPAddress.Parse("2001:db8:1234:5679:dddd:eeee:ffff:2222");
        http.Request.Headers["X-Forwarded-For"]="2001:db8:1234:5678:aaaa:bbbb:cccc:1111";
        Assert.False(NativeSessionPolicy.Valid(http,principal,now));
        http.Connection.RemoteIpAddress=IPAddress.Parse("203.0.113.7");
        Assert.False(NativeSessionPolicy.Valid(http,principal,now));
    }
    [Theory]
    [InlineData(null)][InlineData("1")]
    public void Previously_issued_sessions_keep_exact_ipv6_binding(string? binding)
    {
        var now=DateTimeOffset.UtcNow;var address="2001:db8:1234:5678:aaaa:bbbb:cccc:1111";
        var identity=new ClaimsIdentity([new Claim("auth_time",now.ToUnixTimeSeconds().ToString()),new Claim("dkey",new string('a',64)),
            new Claim(NativeSessionPolicy.ModeClaim,"2"),new Claim(NativeSessionPolicy.ProfileClaim,new string('b',64)),
            new Claim(NativeSessionPolicy.IpClaim,DeviceProof.Digest("apollo-session-ip-v1\n"+address))]);
        if(binding is not null)identity.AddClaim(new Claim(NativeSessionPolicy.IpBindingClaim,binding));
        var principal=new ClaimsPrincipal(identity);var http=new DefaultHttpContext();http.Connection.RemoteIpAddress=IPAddress.Parse(address);
        Assert.True(NativeSessionPolicy.Valid(http,principal,now));
        http.Connection.RemoteIpAddress=IPAddress.Parse("2001:db8:1234:5678:dddd:eeee:ffff:2222");
        Assert.False(NativeSessionPolicy.Valid(http,principal,now));
        var unknown=new ClaimsPrincipal(new ClaimsIdentity(identity.Claims.Where(c=>c.Type!=NativeSessionPolicy.IpBindingClaim)
            .Append(new Claim(NativeSessionPolicy.IpBindingClaim,"unsupported"))));
        http.Connection.RemoteIpAddress=IPAddress.Parse(address);
        Assert.False(NativeSessionPolicy.Valid(http,unknown,now));
    }
    [Fact]
    public void IPv4_mapped_addresses_normalize_but_other_IPv4_addresses_still_fail()
    {
        var now=DateTimeOffset.UtcNow;var http=new DefaultHttpContext();http.Connection.RemoteIpAddress=IPAddress.Parse("::ffff:203.0.113.7");
        var principal=new ClaimsPrincipal(new ClaimsIdentity([new Claim("auth_time",now.ToUnixTimeSeconds().ToString()),new Claim("dkey",new string('a',64))]));
        Assert.True(NativeSessionPolicy.Bind(http,principal,new string('b',64),new string('a',64),now,"7"));
        http.Connection.RemoteIpAddress=IPAddress.Parse("203.0.113.7");Assert.True(NativeSessionPolicy.Valid(http,principal,now));
        http.Connection.RemoteIpAddress=IPAddress.Parse("203.0.113.8");Assert.False(NativeSessionPolicy.Valid(http,principal,now));
    }
    [Fact]
    public void Fixed_window_and_observed_IP_cannot_be_extended_by_refresh_or_headers()
    {
        var now = DateTimeOffset.UtcNow;
        var http = new DefaultHttpContext(); http.Connection.RemoteIpAddress = IPAddress.Parse("203.0.113.7");
        var principal = new ClaimsPrincipal(new ClaimsIdentity([new Claim("auth_time", now.ToUnixTimeSeconds().ToString()), new Claim("dkey", new string('a',64))]));
        Assert.True(NativeSessionPolicy.Bind(http, principal, new string('b',64), new string('a',64), now,"7"));
        Assert.True(NativeSessionPolicy.Valid(http, principal, now.AddDays(6)));
        Assert.True(NativeSessionPolicy.Valid(http, principal, now.AddSeconds(604799)));
        Assert.False(NativeSessionPolicy.Valid(http, principal, now.AddDays(7)));
        Assert.False(NativeSessionPolicy.Valid(http, principal, now.AddMinutes(-1)));
        Assert.Equal(now.ToUnixTimeSeconds()+604800,NativeSessionPolicy.Expires(principal));
        http.Connection.RemoteIpAddress = IPAddress.Parse("203.0.113.8");http.Request.Headers["X-Forwarded-For"]="203.0.113.7";
        Assert.False(NativeSessionPolicy.Valid(http,principal,now));
    }
    [Theory]
    [InlineData(null)][InlineData("1")]
    public void Legacy_clients_and_signed_modes_keep_the_original_day(string? days)
    {
        var now=DateTimeOffset.UtcNow;var http=new DefaultHttpContext();http.Connection.RemoteIpAddress=IPAddress.Parse("203.0.113.7");
        var principal=new ClaimsPrincipal(new ClaimsIdentity([new Claim("auth_time",now.ToUnixTimeSeconds().ToString()),new Claim("dkey",new string('a',64))]));
        Assert.True(NativeSessionPolicy.Bind(http,principal,new string('b',64),new string('a',64),now,days));
        Assert.Equal("1",principal.FindFirst(NativeSessionPolicy.ModeClaim)?.Value);
        Assert.Equal(now.ToUnixTimeSeconds()+86400,NativeSessionPolicy.Expires(principal));
        Assert.True(NativeSessionPolicy.Valid(http,principal,now.AddSeconds(86399)));
        Assert.False(NativeSessionPolicy.Valid(http,principal,now.AddDays(1)));
    }
    [Theory]
    [InlineData("0")][InlineData("8")][InlineData("14")][InlineData("forever")]
    public void Unsupported_windows_are_not_bound(string days)
    {
        var now=DateTimeOffset.UtcNow;var http=new DefaultHttpContext();http.Connection.RemoteIpAddress=IPAddress.Parse("203.0.113.7");
        var principal=new ClaimsPrincipal(new ClaimsIdentity([new Claim("auth_time",now.ToUnixTimeSeconds().ToString()),new Claim("dkey",new string('a',64))]));
        Assert.False(NativeSessionPolicy.Bind(http,principal,new string('b',64),new string('a',64),now,days));
        Assert.False(NativeSessionPolicy.Bound(principal));
    }
}
// Test transport peers are supplied in process; production never accepts this
// fixture's mutable peer or a client-provided IP field/header as identity.
public sealed class SessionTestServer : TestServer
{
    public IPAddress Peer=IPAddress.Parse("203.0.113.7");
    protected override void ConfigureWebHost(IWebHostBuilder builder)
    {
        base.ConfigureWebHost(builder);
        builder.ConfigureTestServices(services=>services.AddSingleton<IStartupFilter>(new PeerFilter(this)));
    }
    private sealed class PeerFilter(SessionTestServer server) : IStartupFilter
    {
        public Action<IApplicationBuilder> Configure(Action<IApplicationBuilder> next)=>app=>
        {app.Use((http,forward)=>{http.Connection.RemoteIpAddress=server.Peer;return forward();});next(app);};
    }
}
public sealed class NativeSessionTests : IAsyncLifetime
{
    private readonly SessionTestServer server=new();
    private const string Profile="bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    public Task InitializeAsync()=>server.InitializeAsync();
    public Task DisposeAsync()=>((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New()
    {
        var c=new Customer(server){SessionProfile=Profile,SessionDays="7"};await c.Create();await c.Register();await c.Activate();return c;
    }
    private async Task<HttpResponseMessage> Refresh(Customer c,string? profile=Profile,string? device=null,string? token=null,string? days="7")
    {
        var values=new Dictionary<string,string>{{"client_id","apollo-desktop"},{"grant_type","refresh_token"},{"refresh_token",token??c.RefreshToken},{"device_key",device??DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo())}};
        if(profile is not null)values[NativeSessionPolicy.ProfileParameter]=profile;
        if(days is not null)values[NativeSessionPolicy.LifetimeParameter]=days;
        var response=await c.Api.PostAsync("/connect/token",new FormUrlEncodedContent(values));
        if(response.IsSuccessStatusCode){var body=await response.Content.ReadFromJsonAsync<JsonElement>();c.Token=body.GetProperty("access_token").GetString()!;c.RefreshToken=body.GetProperty("refresh_token").GetString()!;c.Api.DefaultRequestHeaders.Authorization=new("Bearer",c.Token);}
        return response;
    }
    private Task<HttpResponseMessage> Resume(Customer c)=>c.Send("resume","/api/devices/resume",new ResumeDevice(Profile));
    [Fact]
    public async Task IPv6_reboot_address_change_refreshes_and_proves_device_without_extending_week()
    {
        server.Peer=IPAddress.Parse("2001:db8:1234:5678:aaaa:bbbb:cccc:1111");
        using var c=await New();var start=server.Clock.Now;var old=c.RefreshToken;
        server.Clock.Now=start.AddDays(3);server.Peer=IPAddress.Parse("2001:db8:1234:5678:dddd:eeee:ffff:2222");
        Assert.Equal(HttpStatusCode.OK,(await Refresh(c)).StatusCode);Assert.NotEqual(old,c.RefreshToken);
        var response=await Resume(c);Assert.Equal(HttpStatusCode.OK,response.StatusCode);
        var body=await response.Content.ReadFromJsonAsync<JsonElement>();
        Assert.Equal(start.ToUnixTimeSeconds()+604800,body.GetProperty("session").GetProperty("expiresAt").GetInt64());
        await server.WithDb(async db=>{Assert.Single(await db.DeviceRegistrations.ToListAsync());Assert.Single(await db.DeviceAssignments.ToListAsync());Assert.Empty(await db.RunLeases.ToListAsync());});
        server.Peer=IPAddress.Parse("2001:db8:1234:5679:dddd:eeee:ffff:2222");
        Assert.NotEqual(HttpStatusCode.OK,(await Refresh(c)).StatusCode);
    }
    [Fact]
    public async Task Restart_after_recent_login_window_resumes_without_registering_or_transferring_and_refresh_never_extends_week()
    {
        using var c=await New();var start=server.Clock.Now;
        server.Clock.Now=start.AddDays(3);var old=c.RefreshToken;
        Assert.Equal(HttpStatusCode.OK,(await Refresh(c)).StatusCode);Assert.NotEqual(old,c.RefreshToken);
        var response=await Resume(c);Assert.Equal(HttpStatusCode.OK,response.StatusCode);
        var body=await response.Content.ReadFromJsonAsync<JsonElement>();
        Assert.Equal(start.ToUnixTimeSeconds()+604800,body.GetProperty("session").GetProperty("expiresAt").GetInt64());
        Assert.Equal(start.ToUnixTimeSeconds(),body.GetProperty("session").GetProperty("authenticatedAt").GetInt64());
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Send("transfer","/api/devices/transfer",new DeviceAction(c.DeviceId))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Send("register","/api/devices/register",new RegisterDevice(Convert.ToBase64String(c.Key.ExportSubjectPublicKeyInfo()),"PC","software"))).StatusCode);
        await server.WithDb(async db=>{Assert.Single(await db.DeviceRegistrations.ToListAsync());Assert.Single(await db.DeviceAssignments.ToListAsync());Assert.Empty(await db.RunLeases.ToListAsync());Assert.Empty(await db.Entitlements.ToListAsync());});
        server.Clock.Now=start.AddDays(6);Assert.Equal(HttpStatusCode.OK,(await Refresh(c)).StatusCode);Assert.Equal(HttpStatusCode.OK,(await Resume(c)).StatusCode);
        server.Clock.Now=start.AddDays(7);Assert.NotEqual(HttpStatusCode.OK,(await Refresh(c)).StatusCode);
        Assert.Equal(HttpStatusCode.Unauthorized,(await c.Api.GetAsync("/api/account")).StatusCode);
    }
    [Fact]
    public async Task Refresh_cannot_upgrade_an_existing_one_day_session_to_a_week()
    {
        using var c=new Customer(server){SessionProfile=Profile};await c.Create();await c.Register();await c.Activate();var start=server.Clock.Now;
        server.Clock.Now=start.AddHours(23);Assert.Equal(HttpStatusCode.OK,(await Refresh(c,days:"7")).StatusCode);
        var resumed=await Resume(c);Assert.Equal(HttpStatusCode.OK,resumed.StatusCode);
        var body=await resumed.Content.ReadFromJsonAsync<JsonElement>();
        Assert.Equal(start.ToUnixTimeSeconds()+86400,body.GetProperty("session").GetProperty("expiresAt").GetInt64());
        Assert.Equal(start.ToUnixTimeSeconds(),body.GetProperty("session").GetProperty("authenticatedAt").GetInt64());
        server.Clock.Now=start.AddDays(1);Assert.NotEqual(HttpStatusCode.OK,(await Refresh(c,days:"7")).StatusCode);
    }
    [Theory]
    [InlineData("ip")][InlineData("profile")][InlineData("missing-profile")][InlineData("key")]
    public async Task Changed_connection_or_device_details_require_interactive_login(string change)
    {
        using var c=await New();
        if(change=="ip")server.Peer=IPAddress.Parse("203.0.113.8");
        var result=await Refresh(c,change=="missing-profile"?null:change=="profile"?new string('c',64):Profile,change=="key"?new string('d',64):null);
        Assert.NotEqual(HttpStatusCode.OK,result.StatusCode);
    }
    [Theory]
    [InlineData("auto-swing")][InlineData("aim-engine")][InlineData("auto-green")]
    public async Task Remembered_login_keeps_products_separate_and_revocation_live(string owned)
    {
        using var c=await New();var hash=new string('a',64);
        await server.WithDb(async db=>{
            foreach(var product in await db.Products.ToListAsync()){
                db.ResourceReleases.Add(new ResourceRelease{ProductId=product.Id,Version="session-test",Channel=ReleaseChannel.Beta,Sha256=hash,ObjectKey="test/"+product.Key,PublishedAt=server.Clock.Now});
                if(product.Key==owned)db.Entitlements.Add(new Entitlement{AccountId=c.AccountId,ProductId=product.Id,StartsAt=server.Clock.Now,ExpiresAt=server.Clock.Now.AddDays(7),Source=EntitlementSource.OwnerGrant});
            }await db.SaveChangesAsync();
        });
        server.Clock.Now=server.Clock.Now.AddDays(3);Assert.Equal(HttpStatusCode.OK,(await Refresh(c)).StatusCode);Assert.Equal(HttpStatusCode.OK,(await Resume(c)).StatusCode);
        foreach(var product in new[]{"auto-swing","aim-engine","auto-green"}){
            var expected=product==owned?HttpStatusCode.OK:HttpStatusCode.Forbidden;
            Assert.Equal(expected,(await c.Send("menu-access","/api/menus/authorize",new MenuAccessRequest(c.DeviceId,product,Guid.NewGuid()))).StatusCode);
            Assert.Equal(expected,(await c.Send("lease","/api/leases",new LeaseRequest(c.DeviceId,product,hash))).StatusCode);
        }
        await server.WithDb(async db=>{foreach(var grant in await db.Entitlements.ToListAsync())grant.RevokedAt=server.Clock.Now;await db.SaveChangesAsync();});
        Assert.Equal(HttpStatusCode.OK,(await Resume(c)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Send("lease","/api/leases",new LeaseRequest(c.DeviceId,owned,hash))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Send("menu-access","/api/menus/authorize",new MenuAccessRequest(c.DeviceId,owned,Guid.NewGuid()))).StatusCode);
    }
    [Fact]
    public async Task Week_long_login_does_not_extend_a_one_day_script_license()
    {
        using var c=await New();var hash=new string('a',64);
        await server.WithDb(async db=>{
            var product=await db.Products.SingleAsync(p=>p.Key=="auto-swing");
            db.ResourceReleases.Add(new ResourceRelease{ProductId=product.Id,Version="short-license",Channel=ReleaseChannel.Beta,Sha256=hash,ObjectKey="test/short-license",PublishedAt=server.Clock.Now});
            db.Entitlements.Add(new Entitlement{AccountId=c.AccountId,ProductId=product.Id,StartsAt=server.Clock.Now,ExpiresAt=server.Clock.Now.AddDays(1),Source=EntitlementSource.OwnerGrant});
            await db.SaveChangesAsync();
        });
        Assert.Equal(HttpStatusCode.OK,(await c.Send("lease","/api/leases",new LeaseRequest(c.DeviceId,"auto-swing",hash))).StatusCode);
        server.Clock.Now=server.Clock.Now.AddHours(25);
        Assert.Equal(HttpStatusCode.OK,(await Refresh(c)).StatusCode);Assert.Equal(HttpStatusCode.OK,(await Resume(c)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Send("lease","/api/leases",new LeaseRequest(c.DeviceId,"auto-swing",hash))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Send("menu-access","/api/menus/authorize",new MenuAccessRequest(c.DeviceId,"auto-swing",Guid.NewGuid()))).StatusCode);
    }
    [Fact]
    public async Task Remembered_refresh_tokens_still_rotate_and_reject_replay()
    {
        using var c=await New();var old=c.RefreshToken;
        Assert.Equal(HttpStatusCode.OK,(await Refresh(c)).StatusCode);Assert.NotEqual(old,c.RefreshToken);
        Assert.NotEqual(HttpStatusCode.OK,(await Refresh(c,token:old)).StatusCode);
    }
    [Theory]
    [InlineData("disabled")][InlineData("security-stamp")][InlineData("email-verification")]
    public async Task Remembered_login_does_not_bypass_account_security(string change)
    {
        using var c=await New();
        await server.WithDb(async db=>{
            if(change=="disabled")(await db.Accounts.FindAsync(c.AccountId))!.DisabledAt=server.Clock.Now;
            if(change=="security-stamp")(await db.Users.FindAsync(c.AccountId))!.SecurityStamp=Guid.NewGuid().ToString();
            await db.SaveChangesAsync();
        });
        if(change=="email-verification")server.Services.GetRequiredService<PublicHosting>().RequireVerifiedEmail=true;
        Assert.NotEqual(HttpStatusCode.OK,(await Refresh(c)).StatusCode);
        Assert.NotEqual(HttpStatusCode.OK,(await c.Api.GetAsync("/api/account")).StatusCode);
    }
    [Fact]
    public async Task Policy_withdrawal_denies_resume_without_silently_accepting_again()
    {
        using var c=await New();
        Assert.Equal(HttpStatusCode.OK,(await c.Send("revoke-sharing","/api/support/revoke-sharing",new{})).StatusCode);
        Assert.Equal(HttpStatusCode.OK,(await Refresh(c)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await Resume(c)).StatusCode);
        await server.WithDb(async db=>Assert.Null((await db.Accounts.FindAsync(c.AccountId))!.DiagnosticsAcceptedAt));
    }
    [Fact]
    public async Task Revoked_device_cannot_resume_and_wrong_private_key_cannot_supply_proof()
    {
        using var c=await New();using var other=ECDsa.Create(ECCurve.NamedCurves.nistP256);
        var proof=await c.Proof("resume",new ResumeDevice(Profile),other);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Api.PostAsJsonAsync("/api/devices/resume",proof)).StatusCode);
        await server.WithDb(async db=>{(await db.DeviceRegistrations.SingleAsync()).RevokedAt=server.Clock.Now;await db.SaveChangesAsync();});
        Assert.Equal(HttpStatusCode.Forbidden,(await Resume(c)).StatusCode);
    }
}
