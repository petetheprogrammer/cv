using System.Net;
using System.Security.Claims;
using System.Text.RegularExpressions;
using Apollo.Server.Controllers;
using Apollo.Server.Data;
using Apollo.Server.Models;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Diagnostics;
using Microsoft.Extensions.DependencyInjection;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class OwnerUsersTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New(bool owner = false) { var c = new Customer(server); await c.Create(owner); return c; }

    [Fact] public async Task Anonymous_and_customer_cookies_cannot_enumerate_or_read_any_account()
    {
        using var owner = await New(true); using var customer = await New(); using var anonymous = server.Browser();
        foreach (var path in new[] { "/owner/users", $"/owner/users/{owner.AccountId}", $"/owner/users/{customer.AccountId}", "/owner/sign-in-checks" })
        {
            Assert.Equal(HttpStatusCode.Redirect, (await anonymous.GetAsync(path)).StatusCode);
            var denied = await customer.Browser.GetAsync(path);
            Assert.Equal(HttpStatusCode.Forbidden, denied.StatusCode);
            Assert.DoesNotContain(owner.Email, await denied.Content.ReadAsStringAsync());
        }
        await server.WithDb(async db => Assert.False(await db.AdminAuditEvents.AnyAsync(x => x.Action.StartsWith("users."))));
    }

    [Fact] public async Task Owner_sees_accounts_without_reports_and_safe_details_not_credentials()
    {
        using var owner = await New(true); using var customer = await New(); await customer.Register(); await customer.Activate();
        string hash = "", stamp = "";
        await server.WithDb(async db =>
        {
            var user = (await db.Users.FindAsync(customer.AccountId))!; hash = user.PasswordHash!; stamp = user.SecurityStamp!;
            user.EmailConfirmed = true;
            var product = await db.Products.SingleAsync(x => x.Key == "auto-swing");
            db.Entitlements.Add(new Entitlement { AccountId = customer.AccountId, ProductId = product.Id, Source = EntitlementSource.ManualKey,
                StartsAt = server.Clock.Now.AddMinutes(-1), ExpiresAt = server.Clock.Now.AddDays(10) });
            db.DiscordLinks.Add(new DiscordLink { AccountId = customer.AccountId, DiscordUserId = "123456789012345678",
                GuildId = "123456789012345679", RoleId = "123456789012345680", LinkedAt = server.Clock.Now, NextAttemptAt = server.Clock.Now.AddDays(1) });
            await db.SaveChangesAsync();
        });
        var dashboard = await owner.Browser.GetStringAsync("/owner"); Assert.Contains("href=\"/owner/users\"", dashboard);
        var list = await owner.Browser.GetAsync("/owner/users"); Assert.Equal(HttpStatusCode.OK, list.StatusCode);
        Assert.True(list.Headers.CacheControl!.NoStore);
        var html = await list.Content.ReadAsStringAsync(); Assert.Contains(customer.Email, html); Assert.Contains(owner.Email, html);
        Assert.Contains("Verified", html); Assert.Contains("1 license(s)", html); Assert.Contains("1 PC(s)", html);
        var details = await owner.Browser.GetAsync($"/owner/users/{customer.AccountId}"); Assert.Equal(HttpStatusCode.OK, details.StatusCode);
        Assert.True(details.Headers.CacheControl!.NoStore);
        html += await details.Content.ReadAsStringAsync();
        Assert.Contains("Test PC", html); Assert.Contains(DeviceProof.KeyId(customer.Key.ExportSubjectPublicKeyInfo()), html);
        Assert.Contains("Linked for licensing", html); Assert.Contains("ManualKey", html); Assert.Contains("123456789012345678", html);
        Assert.Contains("No tickets submitted", html); Assert.Contains("/account/request-email", html);
        foreach (var secret in new[] { hash, stamp, Customer.Password, customer.Token, customer.RefreshToken, Convert.ToBase64String(customer.Key.ExportSubjectPublicKeyInfo()) })
            Assert.DoesNotContain(secret, html);
        await server.WithDb(async db =>
        {
            Assert.Empty(await db.AccountMailEntries.ToListAsync()); Assert.Empty(await db.RunLeases.ToListAsync());
            var user = (await db.Users.FindAsync(customer.AccountId))!; Assert.Equal(hash, user.PasswordHash); Assert.Equal(stamp, user.SecurityStamp);
            var audit = await db.AdminAuditEvents.SingleAsync(x => x.Action == "users.read"); Assert.Equal(owner.AccountId, audit.ActorAccountId);
            Assert.Equal(customer.AccountId.ToString(), audit.SubjectId); Assert.Equal("{}", audit.DataJson);
        });
    }

    [Fact] public async Task Pagination_visits_every_account_and_search_is_literal_case_insensitive_and_bounded()
    {
        using var owner = await New(true);
        await server.WithDb(async db =>
        {
            for (var i = 0; i < 103; i++) db.Accounts.Add(new Account { Subject = "fixture-" + i, Email = $"directory-{i:D3}@example.test", CreatedAt = server.Clock.Now });
            await db.SaveChangesAsync();
        });
        var ids = new HashSet<string>();
        foreach (var page in new[] { 1, 2, 3 })
        {
            var html = await owner.Browser.GetStringAsync($"/owner/users?page={page}");
            var rows = Regex.Matches(html, "data-account-id=\"([^\"]+)\""); Assert.Equal(page < 3 ? 50 : 4, rows.Count);
            foreach (Match row in rows) Assert.True(ids.Add(row.Groups[1].Value), "Stable pagination must not repeat accounts.");
            Assert.Equal(page < 3, html.Contains("Next page"));
        }
        Assert.Equal(104, ids.Count);
        var match = await owner.Browser.GetStringAsync("/owner/users?q=DIRECTORY-042"); Assert.Single(Regex.Matches(match, "data-account-id="));
        Assert.Contains("directory-042@example.test", match);
        Assert.Single(Regex.Matches(await owner.Browser.GetStringAsync($"/owner/users?q={owner.AccountId}"), "data-account-id="));
        Assert.Empty(Regex.Matches(await owner.Browser.GetStringAsync("/owner/users?q=%25"), "data-account-id="));
        foreach (var query in new[] { "page=0", "page=-1", "page=1000001", "page=not-an-integer", "q=" + new string('a', 321) })
            Assert.Equal(HttpStatusCode.BadRequest, (await owner.Browser.GetAsync("/owner/users?" + query)).StatusCode);
        await server.WithDb(async db =>
        {
            var audits = await db.AdminAuditEvents.Where(x => x.Action == "users.list").ToListAsync(); Assert.Equal(6, audits.Count);
            Assert.All(audits, x => { Assert.Equal("{}", x.DataJson); Assert.DoesNotContain("DIRECTORY", x.SubjectId); });
        });
    }

    [Fact] public async Task Page_device_summaries_are_bounded_per_account_with_constant_database_calls()
    {
        using var owner = await New(true);
        var now = DateTimeOffset.FromUnixTimeSeconds(server.Clock.Now.ToUnixTimeSeconds());
        var accounts = Enumerable.Range(0, 50).Select(i => new Account
        {
            Subject = $"batch-{i}", Email = $"batch-{i:D2}@example.test", CreatedAt = now
        }).ToArray();
        await server.WithDb(async db =>
        {
            db.Accounts.AddRange(accounts);
            for (var i = 0; i < 2; ++i)
            {
                for (var j = 0; j < 52; ++j)
                {
                    var device = new DeviceRegistration
                    {
                        AccountId = accounts[i].Id, DisplayName = $"PC-{i}-{j:D2}",
                        KeyThumbprint = $"test-{i}-{j}", PublicKeySpki = [1],
                        LastSeenAt = now.AddMinutes(-j), RevokedAt = j == 1 ? now : null,
                        ApolloVersion = j == 1 ? "direct" : null, VersionReportedAt = j == 1 ? now : null
                    };
                    db.DeviceRegistrations.Add(device);
                    if (j > 1) continue;
                    foreach (var expired in new[] { false, true })
                    {
                        db.DiagnosticReports.Add(new DiagnosticReport
                        {
                            AccountId = accounts[i].Id, DeviceId = device.Id, CollectedAt = now.AddHours(-2),
                            ReceivedAt = expired ? now : now.AddHours(-1), DeleteAfter = expired ? now : now.AddDays(1),
                            ApolloVersion = expired ? "expired" : $"fallback-{i}", ObservedIp = "127.0.0.1", ProfileJson = "{}"
                        });
                    }
                }
            }
            await db.SaveChangesAsync();
        });

        var calls = 0;
        var options = new DbContextOptionsBuilder<ApolloDbContext>().UseNpgsql(server.Connection)
            .UseOpenIddict().LogTo(_ => ++calls, [RelationalEventId.CommandExecuted]).Options;
        await using var context = new ApolloDbContext(options);
        var http = new DefaultHttpContext { User = new ClaimsPrincipal(new ClaimsIdentity(
            [new Claim(ClaimTypes.NameIdentifier, owner.AccountId.ToString())], "fixture")) };
        var controller = new OwnerUsersController(context, server.Clock, server.Services.GetRequiredService<PublicHosting>())
            { ControllerContext = new ControllerContext { HttpContext = http } };
        async Task<OwnerUserList> List(string query) =>
            Assert.IsType<OwnerUserList>(Assert.IsType<ViewResult>(await controller.Index(query)).Model);

        Assert.Single((await List("batch-00@")).Users);
        var singleCalls = calls;
        calls = 0;
        var page = await List("batch-");
        Assert.Equal(50, page.Users.Count);
        for (var i = 0; i < 2; ++i)
        {
            var devices = page.Users.Single(user => user.Id == accounts[i].Id).Devices;
            Assert.Equal(Enumerable.Range(0, 50).Select(j => $"PC-{i}-{j:D2}"), devices.Select(d => d.Name));
            Assert.Equal($"fallback-{i}", devices[0].ApolloVersion);
            Assert.Equal(now.AddHours(-1), devices[0].VersionReportedAt);
            Assert.NotNull(devices[1].RevokedAt);
            Assert.Equal("direct", devices[1].ApolloVersion);
            Assert.Equal(now, devices[1].VersionReportedAt);
        }
        Assert.Equal(48, page.Users.Count(user => user.Devices.Count == 0));
        // Owner check, count, page, device summaries and the audit insert.
        Assert.Equal(5, singleCalls);
        Assert.Equal(singleCalls, calls);
        calls = 0;
        var detail = Assert.IsType<OwnerUserDetails>(Assert.IsType<ViewResult>(await controller.Details(accounts[0].Id)).Model);
        Assert.Equal(7, calls);
        Assert.Null(detail.LockedUntil);
        Assert.Null(detail.DiscordUserId);
        Assert.Equal(page.Users.Single(u => u.Id == accounts[0].Id).Devices.Select(d => (d.Name, d.ApolloVersion)),
            detail.Devices.Select(d => (d.Name, d.ApolloVersion)));
    }

    [Fact] public async Task Html_is_encoded_and_disabled_or_legacy_accounts_remain_visible()
    {
        using var owner = await New(true); using var customer = await New();
        var legacyId = Guid.NewGuid();
        await server.WithDb(async db =>
        {
            (await db.Accounts.FindAsync(customer.AccountId))!.DisabledAt = server.Clock.Now;
            db.Accounts.Add(new Account { Id = legacyId, Subject = "legacy-fixture", Email = "<script>owner-directory</script>@example.test" });
            await db.SaveChangesAsync();
        });
        var html = await owner.Browser.GetStringAsync("/owner/users?q=" + Uri.EscapeDataString("<script>"));
        Assert.Contains("&lt;script&gt;", html); Assert.DoesNotContain("<script>", html); Assert.Contains("Login not provisioned", html);
        html = await owner.Browser.GetStringAsync($"/owner/users/{legacyId}"); Assert.Contains("&lt;script&gt;", html); Assert.DoesNotContain("<script>", html);
        html = await owner.Browser.GetStringAsync($"/owner/users/{customer.AccountId}"); Assert.Contains("Disabled", html);
        Assert.Contains(customer.Email, await owner.Browser.GetStringAsync("/owner/users"));
    }

    [Fact] public async Task Details_scope_licenses_devices_and_tickets_to_selected_account_and_label_expiry()
    {
        using var owner = await New(true); using var a = await New(); using var b = await New(); await a.Register(); await b.Register();
        await server.WithDb(async db =>
        {
            var product = await db.Products.SingleAsync(x => x.Key == "auto-swing");
            foreach (var state in new[] { "active", "expired", "revoked", "future" }) db.Entitlements.Add(new Entitlement {
                AccountId = a.AccountId, ProductId = product.Id, Source = EntitlementSource.OwnerGrant,
                StartsAt = state == "future" ? server.Clock.Now.AddDays(1) : server.Clock.Now.AddDays(-2),
                ExpiresAt = state == "expired" ? server.Clock.Now.AddDays(-1) : server.Clock.Now.AddDays(3),
                RevokedAt = state == "revoked" ? server.Clock.Now : null });
            db.SupportTickets.Add(new SupportTicket { AccountId = a.AccountId, Subject = "selected-account-ticket", Message = "fixture", CreatedAt = server.Clock.Now });
            db.SupportTickets.Add(new SupportTicket { AccountId = b.AccountId, Subject = "different-account-ticket", Message = "fixture", CreatedAt = server.Clock.Now });
            await db.SaveChangesAsync();
        });
        var html = await owner.Browser.GetStringAsync($"/owner/users/{a.AccountId}");
        foreach (var status in new[] { "Active", "Expired", "Revoked", "Not started" }) Assert.Contains($"<td>{status}</td>", html);
        Assert.Contains("selected-account-ticket", html); Assert.DoesNotContain("different-account-ticket", html); Assert.DoesNotContain(b.Email, html);
        Assert.Contains(DeviceProof.KeyId(a.Key.ExportSubjectPublicKeyInfo()), html); Assert.DoesNotContain(DeviceProof.KeyId(b.Key.ExportSubjectPublicKeyInfo()), html);
        await server.WithDb(async db => { (await db.Products.SingleAsync(x => x.Key == "auto-swing")).IsActive = false; await db.SaveChangesAsync(); });
        Assert.Contains("Product disabled", await owner.Browser.GetStringAsync($"/owner/users/{a.AccountId}"));
        Assert.Contains("0 license(s)", await owner.Browser.GetStringAsync("/owner/users?q=" + Uri.EscapeDataString(a.Email)));
        Assert.Equal(HttpStatusCode.NotFound, (await owner.Browser.GetAsync($"/owner/users/{Guid.NewGuid()}")).StatusCode);
    }

    [Fact] public async Task Fresh_owner_role_disabled_state_and_required_MFA_are_enforced_on_every_page()
    {
        using var owner = await New(true);
        var hosting = server.Services.GetRequiredService<PublicHosting>(); hosting.RequireOwnerMfa = true;
        async Task Denied() { foreach (var path in new[] { "/owner/users", $"/owner/users/{owner.AccountId}", "/owner/sign-in-checks" }) Assert.Equal(HttpStatusCode.Forbidden, (await owner.Browser.GetAsync(path)).StatusCode); }
        await Denied();
        var setup = await TestServer.Form(owner.Browser, "/account/authenticator/start", new() { ["password"] = Customer.Password }, "/account/authenticator");
        var key = Regex.Match(await setup.Content.ReadAsStringAsync(), "<code>([^<]+)</code>").Groups[1].Value; Assert.NotEmpty(key);
        await TestServer.Form(owner.Browser, "/account/authenticator/enable", new() { ["password"] = Customer.Password, ["code"] = AccountSecurityTests.Totp(key) }, "/account/authenticator");
        foreach (var path in new[] { "/owner/users", $"/owner/users/{owner.AccountId}", "/owner/sign-in-checks" }) Assert.Equal(HttpStatusCode.OK, (await owner.Browser.GetAsync(path)).StatusCode);
        await server.WithDb(async db => { (await db.Accounts.FindAsync(owner.AccountId))!.Role = AccountRole.Customer; await db.SaveChangesAsync(); }); await Denied();
        await server.WithDb(async db => { var a = (await db.Accounts.FindAsync(owner.AccountId))!; a.Role = AccountRole.Owner; a.DisabledAt = server.Clock.Now; await db.SaveChangesAsync(); }); await Denied();
    }

    [Fact] public async Task Controller_defense_in_depth_rejects_owner_on_public_ingress()
    {
        using var owner = await New(true);
        using var scope = server.Services.CreateScope(); var db = scope.ServiceProvider.GetRequiredService<ApolloDbContext>();
        var http = new DefaultHttpContext { User = new ClaimsPrincipal(new ClaimsIdentity(new[] { new Claim(ClaimTypes.NameIdentifier, owner.AccountId.ToString()) }, "fixture")) };
        http.Items[typeof(PublicHosting)] = true;
        var controller = new OwnerUsersController(db, server.Clock, server.Services.GetRequiredService<PublicHosting>()) { ControllerContext = new ControllerContext { HttpContext = http } };
        var list = await Assert.ThrowsAsync<ApiFault>(() => controller.Index(null)); Assert.Equal(404, list.Status);
        var detail = await Assert.ThrowsAsync<ApiFault>(() => controller.Details(owner.AccountId)); Assert.Equal(404, detail.Status);
        var checks = await Assert.ThrowsAsync<ApiFault>(() => controller.SignInChecks(new Apollo.Server.Diagnostics.NativeSignInChecks(server.Clock))); Assert.Equal(404, checks.Status);
        Assert.False(await db.AdminAuditEvents.AnyAsync(x => x.Action.StartsWith("users.")));
    }
}
