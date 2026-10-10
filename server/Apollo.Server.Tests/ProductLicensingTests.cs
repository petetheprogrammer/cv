using System.Net;
using System.Text.RegularExpressions;
using Apollo.Server.Data;
using Apollo.Server.Licensing;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class ProductLicensingTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();

    [Theory]
    [InlineData("aim-engine", "auto-green")]
    [InlineData("auto-green", "auto-swing")]
    [InlineData("auto-swing", "aim-engine")]
    public async Task Key_grants_only_its_product_and_revocation_denies_menu_and_run_renewal(string product, string other)
    {
        using var owner = new Customer(server); await owner.Create(true);
        using var customer = new Customer(server); await customer.Create(); await customer.Register(); await customer.Activate();
        var response = await TestServer.Form(owner.Browser, "/owner/keys", new() { ["product"] = product, ["days"] = "30" });
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        var key = Regex.Match(await response.Content.ReadAsStringAsync(), "SV-(?:[A-F0-9]{5}-){7}[A-F0-9]{5}").Value;
        Assert.NotEmpty(key);
        Assert.Equal(HttpStatusCode.OK, (await customer.Send("redeem", "/api/keys/redeem", new RedeemRequest(key))).StatusCode);
        var hash = new string('a', 64); var otherHash = new string('b', 64);
        await server.WithDb(async db => {
            foreach (var (name, digest) in new[] { (product, hash), (other, otherHash) })
                db.ResourceReleases.Add(new ResourceRelease { ProductId = (await db.Products.SingleAsync(x => x.Key == name)).Id,
                    Version = "test-1", Channel = ReleaseChannel.Beta, Sha256 = digest, ObjectKey = $"test/{name}", PublishedAt = server.Clock.Now });
            await db.SaveChangesAsync();
        });
        Task<HttpResponseMessage> Menu(string name) => customer.Send("menu-access", "/api/menus/authorize", new MenuAccessRequest(customer.DeviceId, name, Guid.NewGuid()));
        Task<HttpResponseMessage> Lease(string name, string digest) => customer.Send("lease", "/api/leases", new LeaseRequest(customer.DeviceId, name, digest));
        Assert.Equal(HttpStatusCode.OK, (await Menu(product)).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await Lease(product, hash)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Menu(other)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(other, otherHash)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(product, otherHash)).StatusCode);
        Guid keyId = Guid.Empty;
        await server.WithDb(async db => keyId = (await db.RedemptionKeys.SingleAsync()).Id);
        Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(owner.Browser, $"/owner/keys/{keyId}/revoke", new(), $"/owner/keys/{keyId}")).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Menu(product)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(product, hash)).StatusCode);
        await server.WithDb(async db => Assert.NotNull((await db.Entitlements.SingleAsync()).RevokedAt));
    }
}
