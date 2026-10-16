using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Apollo.Server.Data;
using Apollo.Server.Diagnostics;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class ActivityTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    private const string Hash = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New(bool owner = false) { var c = new Customer(server); await c.Create(owner); await c.Register(); return c; }
    private async Task<string> License(Customer c, string product = "auto-swing")
    {
        await c.Activate();
        await server.WithDb(async db => {
            var p = await db.Products.SingleAsync(x => x.Key == product);
            db.Entitlements.Add(new() { AccountId = c.AccountId, ProductId = p.Id, Source = EntitlementSource.OwnerGrant,
                StartsAt = server.Clock.Now.AddMinutes(-1), ExpiresAt = server.Clock.Now.AddDays(1) });
            if (!await db.ResourceReleases.AnyAsync(x => x.ProductId == p.Id && x.Sha256 == Hash))
                db.ResourceReleases.Add(new() { ProductId = p.Id, Version = "activity-test", Sha256 = Hash,
                    ObjectKey = product + "/activity-test", PublishedAt = server.Clock.Now, Channel = ReleaseChannel.Beta });
            await db.SaveChangesAsync();
        });
        var response = await c.Send("lease", "/api/leases", new LeaseRequest(c.DeviceId, product, Hash));
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        return DeviceProof.Digest((await response.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("token").GetString()!);
    }
    private Task<HttpResponseMessage> Send(Customer c, ActivityRequest r) => c.Send("activity", "/api/activity", r);
    private static ActivityRequest Heartbeat(Customer c, string version = "0.4.6") => new(c.DeviceId, version, Guid.Empty, 0, null);

    [Fact] public async Task Version_heartbeat_needs_device_proof_but_no_script_license_and_creates_no_access()
    {
        using var c = await New();
        Assert.Equal(HttpStatusCode.OK, (await Send(c, Heartbeat(c))).StatusCode);
        await server.WithDb(async db => {
            var d = await db.DeviceRegistrations.SingleAsync(); Assert.Equal("0.4.6", d.ApolloVersion); Assert.NotNull(d.VersionReportedAt);
            Assert.Empty(await db.SwingActivities.ToListAsync()); Assert.Empty(await db.Entitlements.ToListAsync());
            Assert.Empty(await db.RunLeases.ToListAsync()); Assert.Empty(await db.DeviceAssignments.ToListAsync());
        });
    }

    [Fact] public async Task Cumulative_retries_out_of_order_and_concurrent_updates_count_once_and_sum_sessions()
    {
        using var c = await New(); var lease = await License(c); var id = Guid.NewGuid();
        var report = new ActivityRequest(c.DeviceId, "0.4.6", id, 7, lease);
        foreach (var count in new[] { 7, 7, 3, 12 }) Assert.Equal(HttpStatusCode.OK, (await Send(c, report with { TotalSwings = count })).StatusCode);
        var concurrent = await Task.WhenAll(Send(c, report with { TotalSwings = 18 }), Send(c, report with { TotalSwings = 16 }));
        Assert.All(concurrent, x => Assert.Equal(HttpStatusCode.OK, x.StatusCode));
        Assert.Equal(HttpStatusCode.OK, (await Send(c, report with { CounterId = Guid.NewGuid(), TotalSwings = 2 })).StatusCode);
        await server.WithDb(async db => { Assert.Equal(20, await db.SwingActivities.SumAsync(x => x.Total)); Assert.Equal(2, await db.SwingActivities.CountAsync()); Assert.Single(await db.RunLeases.ToListAsync()); });
    }

    [Fact] public async Task No_license_other_script_expiry_and_revocation_cannot_increase_counts()
    {
        using var c = await New(); var r = new ActivityRequest(c.DeviceId, "0.4.6", Guid.NewGuid(), 1, new string('a', 64));
        Assert.Equal(HttpStatusCode.Forbidden, (await Send(c, r)).StatusCode);
        var otherLease = await License(c, "aim-engine");
        Assert.Equal(HttpStatusCode.Forbidden, (await Send(c, r with { LeaseDigest = otherLease })).StatusCode);
        var lease = await License(c); r = r with { LeaseDigest = lease };
        Assert.Equal(HttpStatusCode.OK, (await Send(c, r)).StatusCode);
        await server.WithDb(async db => { await db.Entitlements.Where(x => x.AccountId == c.AccountId && x.Product.Key == "auto-swing").ExecuteUpdateAsync(s => s.SetProperty(x => x.RevokedAt, server.Clock.Now)); });
        Assert.Equal(HttpStatusCode.Forbidden, (await Send(c, r with { TotalSwings = 2 })).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await Send(c, r)).StatusCode); // Ack of already recorded data adds nothing.
        server.Clock.Now = server.Clock.Now.AddMinutes(16);
        Assert.Equal(HttpStatusCode.Forbidden, (await Send(c, r with { TotalSwings = 3 })).StatusCode);
        await server.WithDb(async db => Assert.Equal(1, await db.SwingActivities.SumAsync(x => x.Total)));
    }

    [Fact] public async Task Proof_replay_cross_account_device_and_counter_substitution_are_rejected()
    {
        using var a = await New(); using var b = await New(); using var anonymous = server.Browser();
        Assert.Equal(HttpStatusCode.Unauthorized, (await anonymous.PostAsJsonAsync("/api/activity", new {})).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Send(a, Heartbeat(a) with { DeviceId = b.DeviceId })).StatusCode);
        var proof = await a.Proof("activity", Heartbeat(a));
        Assert.Equal(HttpStatusCode.OK, (await a.Api.PostAsJsonAsync("/api/activity", proof)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await a.Api.PostAsJsonAsync("/api/activity", proof)).StatusCode);
        var id = Guid.NewGuid(); var lease = await License(a);
        Assert.Equal(HttpStatusCode.OK, (await Send(a, new(a.DeviceId, "0.4.6", id, 1, lease))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Send(b, new(b.DeviceId, "0.4.6", id, 1, lease))).StatusCode);
    }

    [Fact] public async Task Malformed_versions_counts_and_unknown_fields_are_rejected()
    {
        using var c = await New();
        foreach (var version in new[] { "", "<script>", new string('1', 65), "0.4.6\nsecret" })
            Assert.Equal(HttpStatusCode.BadRequest, (await Send(c, Heartbeat(c, version))).StatusCode);
        foreach (var count in new long[] { -1, 1_000_001 })
            Assert.Equal(HttpStatusCode.BadRequest, (await Send(c, Heartbeat(c) with { TotalSwings = count })).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Send("activity", "/api/activity", new { unexpected = true })).StatusCode);
    }

    [Theory] [InlineData(false)] [InlineData(true)]
    public async Task Withdrawal_deletes_activity_and_version_and_blocks_late_uploads(bool browser)
    {
        using var c = await New(); var lease = await License(c); var r = new ActivityRequest(c.DeviceId, "0.4.6", Guid.NewGuid(), 9, lease);
        Assert.Equal(HttpStatusCode.OK, (await Send(c, r)).StatusCode);
        if (browser) Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(c.Browser, "/support/sharing", new() { ["enabled"] = "false" }, "/support")).StatusCode);
        else Assert.Equal(HttpStatusCode.OK, (await c.Send("revoke-sharing", "/api/support/revoke-sharing", new {})).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Send(c, r)).StatusCode);
        await server.WithDb(async db => { Assert.Empty(await db.SwingActivities.ToListAsync()); var d = await db.DeviceRegistrations.SingleAsync(); Assert.Null(d.ApolloVersion); Assert.Null(d.VersionReportedAt); });
    }

    [Fact] public async Task Owner_list_and_details_link_email_versions_and_totals_and_filter_latest_per_device()
    {
        using var owner = await New(true); using var c = await New(); using var other = await New();
        var lease = await License(c);
        Assert.Equal(HttpStatusCode.OK, (await Send(c, new(c.DeviceId, "0.4.6", Guid.NewGuid(), 23, lease))).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await Send(other, Heartbeat(other, "0.4.5"))).StatusCode);
        await server.WithDb(async db => {
            foreach (var customer in new[] { c, owner }) db.DiagnosticReports.Add(new() { AccountId = customer.AccountId, DeviceId = customer.DeviceId,
                ApolloVersion = "0.4.4", CollectedAt = server.Clock.Now.AddDays(-1), ReceivedAt = server.Clock.Now.AddDays(-1), DeleteAfter = server.Clock.Now.AddDays(20), ObservedIp = "192.0.2.1", ProfileJson = "{}" });
            await db.SaveChangesAsync();
        });
        var list = await owner.Browser.GetStringAsync("/owner/users?apolloVersion=0.4.6");
        Assert.Contains(c.Email, list); Assert.DoesNotContain(other.Email, list); Assert.Contains("data-swing-total=\"23\"", list);
        var older = await owner.Browser.GetStringAsync("/owner/users?apolloVersion=0.4.4");
        Assert.Contains(owner.Email, older); Assert.DoesNotContain(c.Email, older); // Current report supersedes old diagnostics.
        var detail = await owner.Browser.GetStringAsync($"/owner/users/{c.AccountId}");
        Assert.Contains("0.4.6", detail); Assert.Contains("23 reported", detail); Assert.Contains("not confirmed", detail);
        Assert.DoesNotContain(c.Token, detail); Assert.DoesNotContain(lease, detail);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Browser.GetAsync("/owner/users?apolloVersion=0.4.6")).StatusCode);
    }
}
