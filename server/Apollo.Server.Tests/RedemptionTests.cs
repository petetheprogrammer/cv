using System.Net;
using System.Text.RegularExpressions;
using Apollo.Server.Data;
using Apollo.Server.Licensing;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class RedemptionTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New(bool owner = false) { var c = new Customer(server); await c.Create(owner); await c.Register(); return c; }
    private async Task<string> Issue(Customer owner, int days = 30)
    {
        var response = await TestServer.Form(owner.Browser, "/owner/keys", new() { ["product"] = "auto-swing", ["days"] = days.ToString() });
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        var key = Regex.Match(await response.Content.ReadAsStringAsync(), "SV-(?:[A-F0-9]{5}-){7}[A-F0-9]{5}").Value;
        Assert.NotEmpty(key); return key;
    }
    private Task<HttpResponseMessage> Redeem(Customer customer, string key) => customer.Send("redeem", "/api/keys/redeem", new RedeemRequest(key));

    [Fact] public async Task Key_is_random_hashed_single_use_and_grants_only_account_access()
    {
        using var owner = await New(true); using var c = await New();
        var key = await Issue(owner); var second = await Issue(owner); Assert.NotEqual(key, second);
        var response = await Redeem(c, key); Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await Redeem(c, key)).StatusCode);
        await server.WithDb(async db =>
        {
            var row = await db.RedemptionKeys.SingleAsync(x => x.RedeemedBy == c.AccountId);
            Assert.Equal(DeviceProof.Digest(key), row.Digest); Assert.DoesNotContain(key, row.Digest);
            var grant = await db.Entitlements.SingleAsync(); Assert.Equal(c.AccountId, grant.AccountId);
            Assert.Equal(EntitlementSource.ManualKey, grant.Source); Assert.Equal(server.Clock.Now.AddDays(30).ToUnixTimeSeconds(), grant.ExpiresAt!.Value.ToUnixTimeSeconds());
            Assert.False(await db.DeviceAssignments.AnyAsync()); Assert.False(await db.RunLeases.AnyAsync());
            Assert.False(await db.ResourceReleases.AnyAsync()); // No invented package or bypass.
            Assert.DoesNotContain(key, string.Join(" ", await db.AdminAuditEvents.Select(x => x.DataJson).ToListAsync()));
        });
    }
    [Fact] public async Task Concurrent_accounts_can_redeem_exactly_once()
    {
        using var owner = await New(true); using var a = await New(); using var b = await New(); var key = await Issue(owner);
        var results = await Task.WhenAll(Redeem(a, key), Redeem(b, key));
        Assert.Single(results, r => r.StatusCode == HttpStatusCode.OK);
        Assert.Single(results, r => r.StatusCode == HttpStatusCode.BadRequest);
        await server.WithDb(async db => Assert.Equal(1, await db.Entitlements.CountAsync()));
    }
    [Fact] public async Task Browser_redemption_enforces_antiforgery_and_account_isolation()
    {
        using var owner = await New(true); using var a = await New(); using var b = await New(); var key = await Issue(owner);
        Assert.Equal(HttpStatusCode.BadRequest, (await a.Browser.PostAsync("/account/redeem", new FormUrlEncodedContent(new Dictionary<string,string>{{"key",key}}))).StatusCode);
        Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(a.Browser, "/account/redeem", new() { ["key"] = key })).StatusCode);
        Assert.Contains("Auto Swing", await a.Browser.GetStringAsync("/account/redeem"));
        Assert.DoesNotContain("Auto Swing", await b.Browser.GetStringAsync("/account/redeem"));
        Assert.Equal(HttpStatusCode.Forbidden, (await b.Browser.GetAsync("/owner/keys")).StatusCode);
    }
    [Fact] public async Task Expired_revoked_invalid_keys_and_withdrawn_policy_do_not_grant_access()
    {
        using var owner = await New(true); using var c = await New(); var expired = await Issue(owner); var revoked = await Issue(owner); var valid = await Issue(owner);
        await server.WithDb(async db => { foreach(var k in await db.RedemptionKeys.ToListAsync()) { if(k.Digest == DeviceProof.Digest(expired)) k.RedeemBefore=server.Clock.Now.AddDays(-1); if(k.Digest == DeviceProof.Digest(revoked)) k.RevokedAt=server.Clock.Now; } await db.SaveChangesAsync(); });
        foreach(var key in new[]{expired,revoked,"guessed-key"}) Assert.Equal(HttpStatusCode.BadRequest, (await Redeem(c,key)).StatusCode);
        await c.Send("revoke-sharing", "/api/support/revoke-sharing", new{});
        Assert.Equal(HttpStatusCode.Forbidden, (await Redeem(c, valid)).StatusCode);
        await server.WithDb(async db => Assert.False(await db.Entitlements.AnyAsync()));
    }
    [Fact] public async Task Replayed_proof_and_copied_token_cannot_redeem()
    {
        using var owner = await New(true); using var c = await New(); var key = await Issue(owner);
        using var wrong = System.Security.Cryptography.ECDsa.Create(System.Security.Cryptography.ECCurve.NamedCurves.nistP256);
        var forged = await c.Proof("redeem", new RedeemRequest(key), wrong);
        Assert.Equal(HttpStatusCode.Forbidden, (await System.Net.Http.Json.HttpClientJsonExtensions.PostAsJsonAsync(c.Api,"/api/keys/redeem",forged)).StatusCode);
        var proof = await c.Proof("redeem", new RedeemRequest(key));
        Assert.Equal(HttpStatusCode.OK, (await System.Net.Http.Json.HttpClientJsonExtensions.PostAsJsonAsync(c.Api,"/api/keys/redeem",proof)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await System.Net.Http.Json.HttpClientJsonExtensions.PostAsJsonAsync(c.Api,"/api/keys/redeem",proof)).StatusCode);
    }
    [Fact] public async Task Additional_key_extends_time_and_revocation_removes_its_grant()
    {
        using var owner = await New(true); using var c = await New();
        await Redeem(c, await Issue(owner)); var second = await Issue(owner, 7); await Redeem(c, second);
        Guid id = default;
        await server.WithDb(async db => { var row = await db.RedemptionKeys.SingleAsync(x=>x.Digest==DeviceProof.Digest(second)); id=row.Id;
            Assert.Equal(server.Clock.Now.AddDays(37).ToUnixTimeSeconds(), (await db.Entitlements.FindAsync(row.EntitlementId))!.ExpiresAt!.Value.ToUnixTimeSeconds()); });
        Assert.Equal(HttpStatusCode.Redirect,(await TestServer.Form(owner.Browser,$"/owner/keys/{id}/revoke",new(),"/owner/keys")).StatusCode);
        await server.WithDb(async db=>Assert.Equal(1,await db.Entitlements.CountAsync(x=>x.RevokedAt!=null)));
    }
    [Fact] public async Task Manual_key_qualifies_for_shared_community_only_while_active()
    {
        using var owner=await New(true);using var c=await New();var key=await Issue(owner);
        await server.WithDb(async db=>Assert.False(await new Apollo.Server.Community.CommunityAccess(db,server.Clock).IsPaid(c.AccountId)));
        await Redeem(c,key);
        await server.WithDb(async db=>Assert.True(await new Apollo.Server.Community.CommunityAccess(db,server.Clock).IsPaid(c.AccountId)));
        server.Clock.Now=server.Clock.Now.AddDays(31);
        await server.WithDb(async db=>Assert.False(await new Apollo.Server.Community.CommunityAccess(db,server.Clock).IsPaid(c.AccountId)));
    }
    [Fact] public async Task Guessing_is_rate_limited_without_creating_entitlements()
    {
        using var c=await New();
        for(var i=0;i<10;i++)Assert.Equal(HttpStatusCode.BadRequest,(await Redeem(c,"invalid"+i)).StatusCode);
        Assert.Equal(HttpStatusCode.TooManyRequests,(await Redeem(c,"invalid-extra")).StatusCode);
        await server.WithDb(async db=>Assert.False(await db.Entitlements.AnyAsync()));
    }
    [Fact] public async Task Additive_key_migration_preserves_accounts_existing_grants_and_keys_on_reapply()
    {
        using var c=await New();
        await server.WithDb(async db=>{
            var accountBefore=(await db.Accounts.FindAsync(c.AccountId))!.Subject;
            var publicKeyBefore=(await db.DeviceRegistrations.SingleAsync()).PublicKeySpki;
            var migrations=db.Database.GetMigrations().ToArray();var index=Array.FindIndex(migrations,x=>x.EndsWith("_ManualKeysAndAccountMail"));Assert.True(index>0);
            var migrator=Microsoft.EntityFrameworkCore.Infrastructure.AccessorExtensions.GetService<Microsoft.EntityFrameworkCore.Migrations.IMigrator>(db);
            await migrator.MigrateAsync(migrations[index-1]);await migrator.MigrateAsync();
            db.ChangeTracker.Clear();
            Assert.Equal(accountBefore,(await db.Accounts.FindAsync(c.AccountId))!.Subject);
            Assert.Equal(publicKeyBefore,(await db.DeviceRegistrations.SingleAsync()).PublicKeySpki);
            Assert.Empty(await db.Database.GetPendingMigrationsAsync());
        });
    }
}
