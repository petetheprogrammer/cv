using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using Apollo.Server.Data;
using Apollo.Server.Licensing;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Xunit;
namespace Apollo.Server.Tests;

public sealed class AccountExperienceTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New(bool owner=false) { var c=new Customer(server);await c.Create(owner);await c.Register();return c; }
    private async Task<string> Key(Customer owner) {
        var r=await TestServer.Form(owner.Browser,"/owner/keys",new(){["product"]="auto-swing",["days"]="30"});
        Assert.Equal(HttpStatusCode.OK,r.StatusCode);
        var key=Regex.Match(await r.Content.ReadAsStringAsync(),"SV-(?:[A-F0-9]{5}-){7}[A-F0-9]{5}").Value;Assert.NotEmpty(key);return key;
    }
    private Task<HttpResponseMessage> Activate(Customer c,string key,Guid? device=null) => c.Send("redeem-activate","/api/keys/activate",new ActivateKeyRequest(key,device??c.DeviceId));
    private async Task Unused(string key) => await server.WithDb(async db=>{
        Assert.Null((await db.RedemptionKeys.SingleAsync(x=>x.Digest==DeviceProof.Digest(key))).RedeemedAt);
        Assert.False(await db.Entitlements.AnyAsync());
    });

    [Fact] public async Task Key_submission_atomically_redeems_and_links_without_issuing_an_execution_lease() {
        using var owner=await New(true);using var c=await New();var key=await Key(owner);
        Assert.Equal(HttpStatusCode.OK,(await Activate(c,key)).StatusCode);
        var status=await c.Api.GetFromJsonAsync<JsonElement>("/api/account");
        Assert.Equal(c.Email,status.GetProperty("email").GetString());Assert.True(status.GetProperty("activeHere").GetBoolean());
        Assert.False(status.GetProperty("needsTransfer").GetBoolean());Assert.Single(status.GetProperty("entitlements").EnumerateArray());
        await server.WithDb(async db=>{Assert.Equal(c.DeviceId,(await db.DeviceAssignments.SingleAsync()).DeviceRegistrationId);Assert.Single(await db.Entitlements.ToListAsync());Assert.False(await db.RunLeases.AnyAsync());});
        Assert.Equal(HttpStatusCode.BadRequest,(await Activate(c,key)).StatusCode);
    }
    [Fact] public async Task Other_PC_conflict_does_not_consume_key_or_move_assignment() {
        using var owner=await New(true);using var first=await New();await first.Activate();
        using var second=new Customer(server){Email=first.Email};await second.Login();await second.Register();var key=await Key(owner);
        Assert.Equal(HttpStatusCode.Conflict,(await Activate(second,key)).StatusCode);await Unused(key);
        await server.WithDb(async db=>Assert.Equal(first.DeviceId,(await db.DeviceAssignments.SingleAsync()).DeviceRegistrationId));
        var status=await second.Api.GetFromJsonAsync<JsonElement>("/api/account");Assert.True(status.GetProperty("needsTransfer").GetBoolean());Assert.False(status.GetProperty("activeHere").GetBoolean());
    }
    [Fact] public async Task Invalid_device_and_stale_login_rollback_key_redemption() {
        using var owner=await New(true);using var c=await New();var key=await Key(owner);
        Assert.Equal(HttpStatusCode.Forbidden,(await Activate(c,key,Guid.NewGuid())).StatusCode);await Unused(key);
        server.Clock.Now=server.Clock.Now.AddMinutes(6);
        Assert.Equal(HttpStatusCode.Forbidden,(await Activate(c,key)).StatusCode);await Unused(key);
        await server.WithDb(async db=>Assert.False(await db.DeviceAssignments.AnyAsync()));
    }
    [Fact] public async Task Withdrawal_expired_and_revoked_keys_cannot_activate() {
        using var owner=await New(true);using var c=await New();var key=await Key(owner);
        Assert.Equal(HttpStatusCode.BadRequest,(await Activate(c,"invalid-key")).StatusCode);
        await server.WithDb(async db=>{(await db.RedemptionKeys.SingleAsync()).RedeemBefore=server.Clock.Now;await db.SaveChangesAsync();});
        Assert.Equal(HttpStatusCode.BadRequest,(await Activate(c,key)).StatusCode);await Unused(key);
        await server.WithDb(async db=>{var row=await db.RedemptionKeys.SingleAsync();row.RedeemBefore=server.Clock.Now.AddDays(1);row.RevokedAt=server.Clock.Now;await db.SaveChangesAsync();});
        Assert.Equal(HttpStatusCode.BadRequest,(await Activate(c,key)).StatusCode);await Unused(key);
        await c.Send("revoke-sharing","/api/support/revoke-sharing",new{});
        Assert.Equal(HttpStatusCode.Forbidden,(await Activate(c,key)).StatusCode);await Unused(key);
    }
    [Fact] public async Task Copied_token_and_replayed_device_proofs_cannot_activate_keys() {
        using var owner=await New(true);using var c=await New();var key=await Key(owner);
        using var wrong=ECDsa.Create(ECCurve.NamedCurves.nistP256);
        var payload=new ActivateKeyRequest(key,c.DeviceId);var bad=await c.Proof("redeem-activate",payload,wrong);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Api.PostAsJsonAsync("/api/keys/activate",bad)).StatusCode);await Unused(key);
        var proof=await c.Proof("redeem-activate",payload);
        Assert.Equal(HttpStatusCode.OK,(await c.Api.PostAsJsonAsync("/api/keys/activate",proof)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Api.PostAsJsonAsync("/api/keys/activate",proof)).StatusCode);
        using var anonymous=server.Browser();Assert.Equal(HttpStatusCode.Unauthorized,(await anonymous.PostAsJsonAsync("/api/keys/activate",proof)).StatusCode);
    }
    [Fact] public async Task Concurrent_PCs_cannot_consume_two_keys_and_activate_simultaneously() {
        using var owner=await New(true);using var a=await New();using var b=new Customer(server){Email=a.Email};await b.Login();await b.Register();
        var first=await Key(owner);var second=await Key(owner);
        var results=await Task.WhenAll(Activate(a,first),Activate(b,second));
        Assert.Single(results,x=>x.StatusCode==HttpStatusCode.OK);Assert.Single(results,x=>x.StatusCode==HttpStatusCode.Conflict);
        await server.WithDb(async db=>{Assert.Equal(1,await db.RedemptionKeys.CountAsync(x=>x.RedeemedAt!=null));Assert.Equal(1,await db.Entitlements.CountAsync());Assert.Equal(1,await db.DeviceAssignments.CountAsync());});
    }
    [Fact] public async Task Account_status_isolated_and_excludes_expired_revoked_disabled_products() {
        using var owner=await New(true);using var a=await New();using var b=await New();await Activate(a,await Key(owner));
        var other=await b.Api.GetFromJsonAsync<JsonElement>("/api/account");Assert.Equal(b.Email,other.GetProperty("email").GetString());Assert.Empty(other.GetProperty("entitlements").EnumerateArray());Assert.False(other.GetProperty("activeHere").GetBoolean());
        async Task Empty() {var status=await a.Api.GetFromJsonAsync<JsonElement>("/api/account");Assert.Empty(status.GetProperty("entitlements").EnumerateArray());}
        await server.WithDb(async db=>{var grant=await db.Entitlements.SingleAsync();grant.StartsAt=server.Clock.Now.AddDays(-1);grant.ExpiresAt=server.Clock.Now;await db.SaveChangesAsync();});await Empty();
        await server.WithDb(async db=>{var grant=await db.Entitlements.SingleAsync();grant.ExpiresAt=server.Clock.Now.AddDays(1);grant.RevokedAt=server.Clock.Now;await db.SaveChangesAsync();});await Empty();
        await server.WithDb(async db=>{var grant=await db.Entitlements.Include(x=>x.Product).SingleAsync();grant.RevokedAt=null;grant.Product.IsActive=false;await db.SaveChangesAsync();});await Empty();
        server.Clock.Now=server.Clock.Now.AddDays(30);Assert.Equal(HttpStatusCode.Unauthorized,(await a.Api.GetAsync("/api/account")).StatusCode);
    }
    [Fact] public async Task Browser_login_and_registration_show_account_identity_and_sign_out() {
        using var c=await New();var html=await c.Browser.GetStringAsync("/support");
        Assert.Contains("Signed in to the website",html);Assert.Contains(c.Email,html);Assert.Contains("Return",html,StringComparison.OrdinalIgnoreCase);
        Assert.Contains("does not confirm that the Apollo app is connected",html);
        Assert.Contains("action=\"/account/logout\"",html);Assert.DoesNotContain("href=\"/account/login\">Sign in</a>",html);
        using var fresh=server.Browser();var email="fresh-success@example.test";
        var result=await TestServer.Form(fresh,"/account/register",new(){["email"]=email,["confirmEmail"]=email,["password"]=Customer.Password,["confirmPassword"]=Customer.Password,["acceptDiagnostics"]="true",["policyVersion"]=Apollo.Server.Diagnostics.ProfilePolicy.Version});
        Assert.Equal(HttpStatusCode.Redirect,result.StatusCode);html=await fresh.GetStringAsync(result.Headers.Location!);Assert.Contains(email,html);Assert.Contains("Signed in to the website",html);
        await TestServer.Form(fresh,"/account/logout",new(),"/support");html=await fresh.GetStringAsync("/account/login");Assert.DoesNotContain("account-confirmation",html);Assert.DoesNotContain(email,html);
    }
    [Fact] public async Task Combined_activation_keeps_key_guessing_rate_limits() {
        using var c=await New();
        for(var i=0;i<10;i++)Assert.Equal(HttpStatusCode.BadRequest,(await Activate(c,"invalid-key-"+i)).StatusCode);
        Assert.Equal(HttpStatusCode.TooManyRequests,(await Activate(c,"invalid-extra")).StatusCode);
        await server.WithDb(async db=>{Assert.False(await db.Entitlements.AnyAsync());Assert.False(await db.DeviceAssignments.AnyAsync());});
    }
}
