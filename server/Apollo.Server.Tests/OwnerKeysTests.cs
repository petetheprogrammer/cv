using System.Net;
using System.Globalization;
using System.Security.Claims;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text.RegularExpressions;
using Apollo.Server.Controllers;
using Apollo.Server.Data;
using Apollo.Server.Licensing;
using Apollo.Server.Security;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Infrastructure;
using Microsoft.EntityFrameworkCore.Migrations;
using Microsoft.Extensions.DependencyInjection;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class OwnerKeysTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New(bool owner = false)
    {
        var customer = new Customer(server);
        await customer.Create(owner);
        return customer;
    }
    private async Task<(Guid Id, string Key)> Issue(Customer owner, int days = 30)
    {
        var response = await TestServer.Form(owner.Browser, "/owner/keys", new() { ["product"] = "auto-swing", ["days"] = days.ToString() });
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        var key = Regex.Match(await response.Content.ReadAsStringAsync(), "SV-(?:[A-F0-9]{5}-){7}[A-F0-9]{5}").Value;
        Assert.NotEmpty(key);
        Guid id = default;
        await server.WithDb(async db => id = (await db.RedemptionKeys.SingleAsync(x => x.Digest == DeviceProof.Digest(key))).Id);
        return (id, key);
    }
    private Task<HttpResponseMessage> Reveal(Customer owner, Guid id) =>
        TestServer.Form(owner.Browser, $"/owner/keys/{id}/reveal", new(), "/support");

    [Fact]
    public async Task List_associates_current_email_and_each_keys_access_expiry_without_revealing_secrets()
    {
        using var owner = await New(true); using var customer = await New();
        var first = await Issue(owner); var second = await Issue(owner, 7); var unused = await Issue(owner);
        foreach (var key in new[] { first, second })
            Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(customer.Browser, "/account/redeem", new() { ["key"] = key.Key })).StatusCode);
        await server.WithDb(async db =>
        {
            (await db.Users.FindAsync(customer.AccountId))!.Email = "current-email@example.test";
            await db.SaveChangesAsync();
        });
        var response = await owner.Browser.GetAsync("/owner/keys");
        Assert.True(response.Headers.CacheControl!.NoStore);
        var html = await response.Content.ReadAsStringAsync();
        Assert.Contains($"href=\"/owner/users/{customer.AccountId}\">current-email@example.test", html);
        Assert.DoesNotContain(customer.Email, html);
        Assert.Contains("Account email", html); Assert.Contains("Days added", html); Assert.Contains("Access ends (Eastern)", html);
        Assert.Contains("Ready to redeem", html); Assert.Contains("Active", html); Assert.Contains("Not redeemed", html);
        foreach (var key in new[] { first, second, unused })
        {
            Assert.Contains($"data-key-id=\"{key.Id}\"", html);
            Assert.DoesNotContain(key.Key, html); Assert.DoesNotContain(DeviceProof.Digest(key.Key), html);
        }
        foreach (var (key, days) in new[] { (first, 30), (second, 37) })
        {
            var row = Regex.Match(html, $"<tr data-key-id=\"{key.Id}\".*?</tr>", RegexOptions.Singleline).Value;
            // The machine-readable expiry is UTC; the visible date is Eastern
            // and may fall on the previous day. PostgreSQL keeps microseconds,
            // so assert to seconds instead of comparing .NET's extra tick digit.
            var expiry = server.Clock.Now.AddDays(days).ToString("yyyy-MM-dd'T'HH:mm:ss", CultureInfo.InvariantCulture);
            Assert.Contains($"datetime=\"{expiry}", WebUtility.HtmlDecode(row));
        }
        var detail = await owner.Browser.GetStringAsync($"/owner/keys/{second.Id}");
        Assert.Contains("Access ends", detail);
        Assert.Contains("Redeem before", detail); Assert.Contains("already been used", detail);
        Assert.DoesNotContain(second.Key, detail);
        await server.WithDb(async db => Assert.All(await db.RedemptionKeys.ToListAsync(), row => Assert.DoesNotContain(row.ProtectedKey!, html + detail)));
    }

    [Theory]
    [InlineData("2026-11-19T02:42:00Z", "Nov 18, 2026 at 9:42 PM EST")]
    [InlineData("2026-07-11T02:42:00Z", "Jul 10, 2026 at 10:42 PM EDT")]
    [InlineData("2026-11-01T05:30:00Z", "Nov 1, 2026 at 1:30 AM EDT")]
    [InlineData("2026-11-01T06:30:00Z", "Nov 1, 2026 at 1:30 AM EST")]
    public async Task Key_list_and_details_show_Eastern_expiry_at_date_and_DST_boundaries(string utc, string expected)
    {
        using var owner = await New(true); using var customer = await New();
        var issued = await Issue(owner);
        Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(customer.Browser, "/account/redeem", new() { ["key"] = issued.Key })).StatusCode);
        var expiry = DateTimeOffset.Parse(utc, CultureInfo.InvariantCulture);
        // Set the disposable grant's dates, not the authentication clock. This
        // keeps the fixture independent of real cookie/certificate expiry.
        await server.WithDb(async db =>
        {
            var key = (await db.RedemptionKeys.FindAsync(issued.Id))!;
            var grant = (await db.Entitlements.FindAsync(key.EntitlementId))!;
            grant.StartsAt = expiry.AddDays(-30); grant.ExpiresAt = expiry;
            await db.SaveChangesAsync();
        });
        var html = await owner.Browser.GetStringAsync("/owner/keys");
        var row = Regex.Match(html, $"<tr data-key-id=\"{issued.Id}\".*?</tr>", RegexOptions.Singleline).Value;
        Assert.Contains(expected, row);
        Assert.Contains($"datetime=\"{expiry.ToString("O", CultureInfo.InvariantCulture)}\"", WebUtility.HtmlDecode(row));
        var detail = await owner.Browser.GetStringAsync($"/owner/keys/{issued.Id}");
        Assert.Contains($"<dt>Access ends</dt><dd>{expected}</dd>", detail);
        Assert.DoesNotContain(issued.Key, html + detail);
    }

    [Fact]
    public async Task Reveal_is_explicit_audited_and_decryptable_with_a_reloaded_persistent_key_ring()
    {
        using var owner = await New(true); var issued = await Issue(owner);
        Assert.Equal(HttpStatusCode.MethodNotAllowed, (await owner.Browser.GetAsync($"/owner/keys/{issued.Id}/reveal")).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await owner.Browser.PostAsync($"/owner/keys/{issued.Id}/reveal", new FormUrlEncodedContent(new Dictionary<string, string>()))).StatusCode);
        var response = await Reveal(owner, issued.Id);
        Assert.Equal(HttpStatusCode.OK, response.StatusCode); Assert.True(response.Headers.CacheControl!.NoStore);
        Assert.Contains(issued.Key, await response.Content.ReadAsStringAsync());
        await server.WithDb(async db =>
        {
            var row = (await db.RedemptionKeys.FindAsync(issued.Id))!;
            Assert.NotNull(row.ProtectedKey); Assert.DoesNotContain(issued.Key, row.ProtectedKey);
            Assert.Equal(DeviceProof.Digest(issued.Key), row.Digest);
            var audit = await db.AdminAuditEvents.SingleAsync(x => x.Action == "key.reveal");
            Assert.Equal(owner.AccountId, audit.ActorAccountId); Assert.Equal(issued.Id.ToString(), audit.SubjectId); Assert.Equal("{}", audit.DataJson);
            using var certificate = X509CertificateLoader.LoadPkcs12FromFile(Path.Combine(server.Root, "encrypt.pfx"), null);
            var services = new ServiceCollection();
            services.AddDataProtection().SetApplicationName("Apollo.Server")
                .PersistKeysToFileSystem(new DirectoryInfo(Path.Combine(server.Root, "cookie-keys"))).ProtectKeysWithCertificate(certificate);
            using var reloaded = services.BuildServiceProvider();
            var provider = reloaded.GetRequiredService<IDataProtectionProvider>();
            Assert.Equal(issued.Key, provider.CreateProtector("Apollo.RedemptionKey.OwnerReveal.v1", issued.Id.ToString("N")).Unprotect(row.ProtectedKey!));
            Assert.Throws<CryptographicException>(() => provider.CreateProtector("Apollo.RedemptionKey.OwnerReveal.v1", Guid.NewGuid().ToString("N")).Unprotect(row.ProtectedKey!));
        });
    }

    [Fact]
    public async Task Legacy_and_corrupt_copies_fail_clearly_without_changing_redemption()
    {
        using var owner = await New(true); using var customer = await New();
        var legacy = await Issue(owner); var corrupt = await Issue(owner); var other = await Issue(owner);
        await server.WithDb(async db =>
        {
            (await db.RedemptionKeys.FindAsync(legacy.Id))!.ProtectedKey = null;
            (await db.RedemptionKeys.FindAsync(corrupt.Id))!.ProtectedKey = (await db.RedemptionKeys.FindAsync(other.Id))!.ProtectedKey;
            await db.SaveChangesAsync();
        });
        var detail = await owner.Browser.GetStringAsync($"/owner/keys/{legacy.Id}");
        Assert.Contains("cannot be recovered", detail); Assert.DoesNotContain(">Reveal key<", detail);
        foreach (var key in new[] { legacy, corrupt })
        {
            var response = await Reveal(owner, key.Id);
            Assert.Equal(HttpStatusCode.Conflict, response.StatusCode);
            var html = await response.Content.ReadAsStringAsync();
            Assert.DoesNotContain(key.Key, html); Assert.DoesNotContain(other.Key, html);
        }
        Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(customer.Browser, "/account/redeem", new() { ["key"] = legacy.Key })).StatusCode);
        await server.WithDb(async db => Assert.False(await db.AdminAuditEvents.AnyAsync(x => x.Action == "key.reveal")));
    }

    [Fact]
    public async Task Anonymous_customers_disabled_owners_and_missing_MFA_cannot_read_or_reveal_keys()
    {
        using var owner = await New(true); using var customer = await New(); using var anonymous = server.Browser();
        var key = await Issue(owner);
        foreach (var path in new[] { "/owner/keys", $"/owner/keys/{key.Id}" })
        {
            Assert.Equal(HttpStatusCode.Redirect, (await anonymous.GetAsync(path)).StatusCode);
            Assert.Equal(HttpStatusCode.Forbidden, (await customer.Browser.GetAsync(path)).StatusCode);
        }
        Assert.Equal(HttpStatusCode.Forbidden, (await Reveal(customer, key.Id)).StatusCode);
        var hosting = server.Services.GetRequiredService<PublicHosting>(); hosting.RequireOwnerMfa = true;
        Assert.Equal(HttpStatusCode.Forbidden, (await Reveal(owner, key.Id)).StatusCode);
        var setup = await TestServer.Form(owner.Browser, "/account/authenticator/start", new() { ["password"] = Customer.Password }, "/account/authenticator");
        var authenticator = Regex.Match(await setup.Content.ReadAsStringAsync(), "<code>([^<]+)</code>").Groups[1].Value;
        Assert.NotEmpty(authenticator);
        await TestServer.Form(owner.Browser, "/account/authenticator/enable",
            new() { ["password"] = Customer.Password, ["code"] = AccountSecurityTests.Totp(authenticator) }, "/account/authenticator");
        Assert.Equal(HttpStatusCode.OK, (await Reveal(owner, key.Id)).StatusCode);
        hosting.RequireOwnerMfa = false;
        var html = await owner.Browser.GetStringAsync("/owner/keys");
        var token = WebUtility.HtmlDecode(Regex.Match(html, "name=\"__RequestVerificationToken\"[^>]*value=\"([^\"]+)\"").Groups[1].Value);
        await server.WithDb(async db => { (await db.Accounts.FindAsync(owner.AccountId))!.DisabledAt = server.Clock.Now; await db.SaveChangesAsync(); });
        Assert.Equal(HttpStatusCode.Forbidden, (await owner.Browser.PostAsync($"/owner/keys/{key.Id}/reveal",
            new FormUrlEncodedContent(new Dictionary<string, string> { ["__RequestVerificationToken"] = token }))).StatusCode);
        await server.WithDb(async db => Assert.Equal(1, await db.AdminAuditEvents.CountAsync(x => x.Action == "key.reveal")));
    }

    [Fact]
    public async Task Display_handles_legacy_email_html_and_distinguishes_redemption_deadline_from_grant_expiry()
    {
        using var owner = await New(true); using var customer = await New();
        var redeemed = await Issue(owner); var unused = await Issue(owner);
        await TestServer.Form(customer.Browser, "/account/redeem", new() { ["key"] = redeemed.Key });
        await server.WithDb(async db =>
        {
            var legacy = new Account { Subject = "owner-key-display-fixture", Email = "<script>legacy</script>@example.test" };
            db.Accounts.Add(legacy);
            var row = (await db.RedemptionKeys.FindAsync(redeemed.Id))!;
            var grant = (await db.Entitlements.FindAsync(row.EntitlementId))!;
            row.RedeemedBy = legacy.Id; grant.AccountId = legacy.Id;
            row.RedeemBefore = server.Clock.Now.AddDays(-1);
            (await db.RedemptionKeys.FindAsync(unused.Id))!.RedeemBefore = server.Clock.Now;
            await db.SaveChangesAsync();
        });
        var active = await owner.Browser.GetStringAsync($"/owner/keys/{redeemed.Id}");
        Assert.Contains("&lt;script&gt;legacy&lt;/script&gt;", active); Assert.DoesNotContain("<script>legacy", active);
        Assert.Contains("data-status=\"Active\"", active);
        Assert.Contains("Redemption expired", await owner.Browser.GetStringAsync($"/owner/keys/{unused.Id}"));
        await server.WithDb(async db =>
        {
            var grant = await db.Entitlements.SingleAsync(); grant.StartsAt = server.Clock.Now.AddDays(-30); grant.ExpiresAt = server.Clock.Now;
            await db.SaveChangesAsync();
        });
        Assert.Contains("Access expired", await owner.Browser.GetStringAsync($"/owner/keys/{redeemed.Id}"));
        await TestServer.Form(owner.Browser, $"/owner/keys/{redeemed.Id}/revoke", new(), $"/owner/keys/{redeemed.Id}");
        Assert.Contains("data-status=\"Revoked\"", await owner.Browser.GetStringAsync($"/owner/keys/{redeemed.Id}"));
    }

    [Fact]
    public async Task Public_ingress_cannot_read_or_reveal_even_with_an_owner_principal()
    {
        using var owner = await New(true); var key = await Issue(owner);
        using var scope = server.Services.CreateScope();
        var http = new DefaultHttpContext { User = new ClaimsPrincipal(new ClaimsIdentity(new[] { new Claim(ClaimTypes.NameIdentifier, owner.AccountId.ToString()) }, "fixture")) };
        http.Items[typeof(PublicHosting)] = true;
        var controller = new KeysController(scope.ServiceProvider.GetRequiredService<ApolloDbContext>(), scope.ServiceProvider.GetRequiredService<RedemptionService>(),
            scope.ServiceProvider.GetRequiredService<PublicHosting>(), server.Clock) { ControllerContext = new ControllerContext { HttpContext = http } };
        foreach (var call in new Func<Task<IActionResult>>[] { controller.OwnerKeys, () => controller.Details(key.Id), () => controller.Reveal(key.Id) })
            Assert.Equal(404, (await Assert.ThrowsAsync<ApiFault>(call)).Status);
    }

    [Fact]
    public async Task Migration_preserves_legacy_keys_accounts_and_existing_grants()
    {
        using var owner = await New(true); using var customer = await New();
        var redeemed = await Issue(owner); var unused = await Issue(owner);
        await TestServer.Form(customer.Browser, "/account/redeem", new() { ["key"] = redeemed.Key });
        await server.WithDb(async db =>
        {
            var previous = db.Database.GetMigrations().Single(x => x.EndsWith("_ManualKeysAndAccountMail"));
            var grant = await db.Entitlements.SingleAsync(); var grantId = grant.Id; var expires = grant.ExpiresAt;
            var passwordHash = (await db.Users.FindAsync(customer.AccountId))!.PasswordHash;
            var migrator = db.GetService<IMigrator>();
            await migrator.MigrateAsync(previous); await migrator.MigrateAsync(); db.ChangeTracker.Clear();
            Assert.Equal(passwordHash, (await db.Users.FindAsync(customer.AccountId))!.PasswordHash);
            Assert.Equal(expires, (await db.Entitlements.FindAsync(grantId))!.ExpiresAt);
            Assert.Equal(customer.AccountId, (await db.RedemptionKeys.FindAsync(redeemed.Id))!.RedeemedBy);
            var old = (await db.RedemptionKeys.FindAsync(unused.Id))!;
            Assert.Null(old.ProtectedKey); Assert.Equal(DeviceProof.Digest(unused.Key), old.Digest);
            Assert.Empty(await db.Database.GetPendingMigrationsAsync());
        });
        Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(customer.Browser, "/account/redeem", new() { ["key"] = unused.Key })).StatusCode);
        var fresh = await Issue(owner);
        Assert.Contains(fresh.Key, await (await Reveal(owner, fresh.Id)).Content.ReadAsStringAsync());
    }
}
