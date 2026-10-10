using System.Net;
using Apollo.Server.Community;
using Apollo.Server.Data;
using Microsoft.AspNetCore.WebUtilities;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Infrastructure;
using Microsoft.EntityFrameworkCore.Migrations;
using Microsoft.Extensions.DependencyInjection;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class DiscordTests : IAsyncLifetime
{
    private readonly DiscordTestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New()
    {
        var c = new Customer(server);
        await c.Create();
        return c;
    }
    private async Task<string> Begin(Customer c)
    {
        var response = await TestServer.Form(c.Browser, "/community/link", new() { ["acceptLinking"] = "true" }, "/community");
        Assert.Equal(HttpStatusCode.Redirect, response.StatusCode);
        var uri = response.Headers.Location!;
        Assert.Equal("discord.com", uri.Host);
        var query = QueryHelpers.ParseQuery(uri.Query);
        Assert.Equal("identify", query["scope"]);
        Assert.Equal("https://localhost/community/callback", query["redirect_uri"]);
        Assert.DoesNotContain("secret", uri.ToString());
        return query["state"].ToString();
    }
    private static string Callback(string state, string? code = null) => QueryHelpers.AddQueryString("/community/callback", new Dictionary<string, string?>
        { ["code"] = code ?? Guid.NewGuid().ToString("N"), ["state"] = state });
    private async Task Link(Customer c)
    {
        var response = await c.Browser.GetAsync(Callback(await Begin(c)));
        Assert.Equal("/community?result=linked", response.Headers.Location?.ToString());
    }
    private async Task<bool> Sync()
    {
        using var scope = server.Services.CreateScope();
        return await scope.ServiceProvider.GetRequiredService<DiscordReconciler>().ProcessNext();
    }
    private async Task<bool> Paid(Customer c)
    {
        using var scope = server.Services.CreateScope();
        return await scope.ServiceProvider.GetRequiredService<CommunityAccess>().IsPaid(c.AccountId);
    }
    private Task Pay(Customer c) => server.WithDb(async db =>
    {
        var product = await db.Products.SingleAsync(x => x.Key == "auto-swing");
        var price = new BillingPrice { ProductId = product.Id, Provider = "disposable-test", ProviderPriceId = Guid.NewGuid().ToString(), Currency = "usd", UnitAmountMinor = 1000 };
        var subscription = new Subscription { AccountId = c.AccountId, BillingPrice = price, Provider = "disposable-test", ProviderSubscriptionId = Guid.NewGuid().ToString(), State = SubscriptionState.Active, PaidThrough = server.Clock.Now.AddDays(1) };
        db.Entitlements.Add(new Entitlement { AccountId = c.AccountId, ProductId = product.Id, Source = EntitlementSource.Subscription,
            StartsAt = server.Clock.Now.AddMinutes(-1), Subscription = subscription });
        await db.SaveChangesAsync();
    });

    [Fact]
    public async Task OAuth_links_verified_identity_with_minimal_scope_and_no_token_persistence()
    {
        using var c = await New();
        var page = await c.Browser.GetAsync("/community");
        Assert.Contains("form-action 'self' https://discord.com;", page.Headers.GetValues("Content-Security-Policy").Single());
        var login = await c.Browser.GetAsync("/account/login");
        Assert.DoesNotContain("discord.com", login.Headers.GetValues("Content-Security-Policy").Single());
        var support = await c.Browser.GetAsync("/support");
        Assert.DoesNotContain("discord.com", support.Headers.GetValues("Content-Security-Policy").Single());
        await Link(c);
        Assert.Equal(1, server.Discord.IdentityCalls);
        var html = await c.Browser.GetStringAsync("/community");
        Assert.Contains(server.Discord.UserId, html);
        Assert.DoesNotContain("fixture-user-token", html);
        Assert.DoesNotContain("fixture-refresh-token", html);
        Assert.DoesNotContain("must-not-store", html);
        await server.WithDb(async db =>
        {
            Assert.Equal(server.Discord.UserId, (await db.DiscordLinks.SingleAsync()).DiscordUserId);
            Assert.Empty(await db.DiscordLinkAttempts.ToListAsync());
            Assert.Empty(await db.UserTokens.ToListAsync());
            Assert.Empty(await db.UserLogins.ToListAsync()); // Not an alternate account sign-in.
        });
        Assert.Equal(0, server.Discord.Calls); // Role work never runs in the request thread.
    }

    [Fact]
    public async Task Linking_requires_login_antiforgery_explicit_consent_and_current_account()
    {
        using var anon = server.Browser();
        Assert.Equal(HttpStatusCode.Redirect, (await anon.GetAsync("/community")).StatusCode);
        using var c = await New();
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Browser.PostAsync("/community/link", new FormUrlEncodedContent(new Dictionary<string,string> { ["acceptLinking"] = "true" }))).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await TestServer.Form(c.Browser, "/community/link", new(), "/community")).StatusCode);
        var state = await Begin(c);
        await TestServer.Form(c.Browser, "/account/logout", new(), "/support");
        Assert.Equal("/community?result=link_failed", (await c.Browser.GetAsync(Callback(state))).Headers.Location?.ToString());
        await server.WithDb(async db => Assert.False(await db.DiscordLinks.AnyAsync()));
    }

    [Fact]
    public async Task Tampered_missing_expired_replayed_or_other_browser_state_cannot_link()
    {
        using var c = await New();
        var state = await Begin(c);
        using var stranger = server.Browser();
        Assert.Equal("/community?result=link_failed", (await stranger.GetAsync(Callback(state))).Headers.Location?.ToString());
        Assert.Equal("/community?result=link_failed", (await c.Browser.GetAsync(Callback(state + "bad"))).Headers.Location?.ToString());
        Assert.Equal("/community?result=link_failed", (await c.Browser.GetAsync(Callback(""))).Headers.Location?.ToString());
        var callback = Callback(state);
        Assert.Equal("/community?result=linked", (await c.Browser.GetAsync(callback)).Headers.Location?.ToString());
        Assert.Equal("/community?result=link_failed", (await c.Browser.GetAsync(callback)).Headers.Location?.ToString());
        state = await Begin(c);
        server.Clock.Now = server.Clock.Now.AddMinutes(6);
        Assert.Equal("/community?result=link_failed", (await c.Browser.GetAsync(Callback(state))).Headers.Location?.ToString());
        await server.WithDb(async db => Assert.Single(await db.DiscordLinks.ToListAsync()));
    }

    [Fact]
    public async Task Switching_signed_in_account_mid_flow_does_not_link_either_account()
    {
        using var a = await New(); using var b = await New();
        var state = await Begin(a);
        await TestServer.Form(a.Browser, "/account/login", new() { ["email"] = b.Email, ["password"] = Customer.Password });
        Assert.Equal("/community?result=link_failed", (await a.Browser.GetAsync(Callback(state))).Headers.Location?.ToString());
        await server.WithDb(async db => Assert.False(await db.DiscordLinks.AnyAsync()));
    }

    [Fact]
    public async Task Linking_requires_recent_login_and_rejects_spoofed_origin()
    {
        using var c = await New();
        // AllowedHosts permits 127.0.0.1, but it is NOT the configured OAuth issuer.
        c.Browser.DefaultRequestHeaders.Host = "127.0.0.1";
        Assert.Equal(HttpStatusCode.BadRequest, (await TestServer.Form(c.Browser, "/community/link", new() { ["acceptLinking"] = "true" }, "/community")).StatusCode);
        c.Browser.DefaultRequestHeaders.Host = null;
        server.Clock.Now = server.Clock.Now.AddMinutes(6);
        var response = await TestServer.Form(c.Browser, "/community/link", new() { ["acceptLinking"] = "true" }, "/community");
        Assert.Equal("/account/login?returnUrl=%2Fcommunity", response.Headers.Location?.ToString());
        Assert.Equal(0, server.Discord.IdentityCalls);
    }

    [Fact]
    public async Task Missing_paid_through_and_expired_entitlement_fail_closed()
    {
        using var c = await New(); await Pay(c);
        await server.WithDb(async db => { (await db.Subscriptions.SingleAsync()).PaidThrough = null; await db.SaveChangesAsync(); });
        Assert.False(await Paid(c));
        await server.WithDb(async db => { (await db.Subscriptions.SingleAsync()).PaidThrough = server.Clock.Now.AddDays(1); (await db.Entitlements.SingleAsync()).ExpiresAt = server.Clock.Now; await db.SaveChangesAsync(); });
        Assert.False(await Paid(c));
    }

    [Fact]
    public async Task One_discord_identity_cannot_be_claimed_by_two_accounts_even_concurrently()
    {
        using var a = await New(); using var b = await New();
        var states = await Task.WhenAll(Begin(a), Begin(b));
        var results = await Task.WhenAll(a.Browser.GetAsync(Callback(states[0])), b.Browser.GetAsync(Callback(states[1])));
        Assert.Single(results, x => x.Headers.Location?.ToString() == "/community?result=linked");
        Assert.Single(results, x => x.Headers.Location?.ToString() == "/community?result=link_failed");
        await server.WithDb(async db => Assert.Single(await db.DiscordLinks.ToListAsync()));
    }

    [Fact]
    public async Task Paid_members_get_only_subscriber_role_and_expiry_removes_it()
    {
        using var c = await New(); await Link(c); await Pay(c);
        Assert.True(await Paid(c)); Assert.True(await Sync());
        Assert.Contains(FakeDiscord.Role, server.Discord.Roles);
        Assert.Contains(FakeDiscord.OtherRole, server.Discord.Roles);
        Assert.False(await Sync()); // Durable due time prevents busy retry.
        server.Clock.Now = server.Clock.Now.AddDays(1);
        Assert.False(await Paid(c)); Assert.True(await Sync());
        Assert.DoesNotContain(FakeDiscord.Role, server.Discord.Roles);
        Assert.Contains(FakeDiscord.OtherRole, server.Discord.Roles);
        Assert.Equal(2, server.Discord.Writes);
    }

    [Fact]
    public async Task Owner_grants_and_self_reported_checkout_success_do_not_unlock_discord()
    {
        using var c = await New(); await Link(c);
        await server.WithDb(async db => { db.Entitlements.Add(new Entitlement { AccountId = c.AccountId, ProductId = (await db.Products.SingleAsync(x => x.Key == "auto-swing")).Id, Source = EntitlementSource.OwnerGrant }); await db.SaveChangesAsync(); });
        Assert.False(await Paid(c)); await Sync();
        Assert.DoesNotContain(FakeDiscord.Role, server.Discord.Roles);
        await c.Browser.GetAsync("/community?paid=true&subscription=active");
        Assert.False(await Paid(c));
    }

    [Theory]
    [InlineData(SubscriptionState.Incomplete)]
    [InlineData(SubscriptionState.PastDue)]
    [InlineData(SubscriptionState.Canceled)]
    [InlineData(SubscriptionState.Expired)]
    public async Task Non_active_subscription_never_grants_role(SubscriptionState state)
    {
        using var c = await New(); await Pay(c);
        await server.WithDb(async db => { (await db.Subscriptions.SingleAsync()).State = state; await db.SaveChangesAsync(); });
        Assert.False(await Paid(c));
    }

    [Fact]
    public async Task Cancel_at_period_end_keeps_paid_access_but_revocation_or_disabled_account_removes_it()
    {
        using var c = await New(); await Pay(c); await Link(c);
        await server.WithDb(async db => { (await db.Subscriptions.SingleAsync()).CancelAtPeriodEnd = true; await db.SaveChangesAsync(); });
        Assert.True(await Paid(c)); await Sync();
        await server.WithDb(async db => { (await db.Entitlements.SingleAsync()).RevokedAt = server.Clock.Now; await db.SaveChangesAsync(); });
        server.Clock.Now = server.Clock.Now.AddMinutes(2); await Sync();
        Assert.DoesNotContain(FakeDiscord.Role, server.Discord.Roles);
        await server.WithDb(async db => { (await db.Entitlements.SingleAsync()).RevokedAt = null; (await db.Accounts.SingleAsync()).DisabledAt = server.Clock.Now; await db.SaveChangesAsync(); });
        Assert.False(await Paid(c));
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Browser.GetAsync("/community")).StatusCode);
    }

    [Fact]
    public async Task Subscription_account_and_product_must_match_entitlement_and_dates()
    {
        using var a = await New(); using var b = await New(); await Pay(a);
        await server.WithDb(async db => { (await db.Entitlements.SingleAsync()).AccountId = b.AccountId; await db.SaveChangesAsync(); });
        Assert.False(await Paid(a)); Assert.False(await Paid(b));
        await server.WithDb(async db => { var e = await db.Entitlements.SingleAsync(); e.AccountId = a.AccountId; var product = new Product { Key = "other", DisplayName = "Other" }; db.Products.Add(product); e.Product = product; await db.SaveChangesAsync(); });
        Assert.False(await Paid(a));
        await server.WithDb(async db => { var e = await db.Entitlements.SingleAsync(); e.ProductId = (await db.Products.SingleAsync(x => x.Key == "auto-swing")).Id; e.StartsAt = server.Clock.Now.AddHours(1); await db.SaveChangesAsync(); });
        Assert.False(await Paid(a));
    }

    [Fact]
    public async Task Disconnect_retains_cleanup_during_outage_then_deletes_link_and_allows_relink()
    {
        using var a = await New(); using var b = await New(); await Pay(a); await Link(a); await Sync();
        var response = await TestServer.Form(a.Browser, "/community/disconnect", new(), "/community");
        Assert.Equal(HttpStatusCode.Redirect, response.StatusCode);
        server.Discord.Failure = HttpStatusCode.ServiceUnavailable;
        await Sync();
        await server.WithDb(async db => Assert.NotNull((await db.DiscordLinks.SingleAsync()).DisconnectRequestedAt));
        var blocked = await b.Browser.GetAsync(Callback(await Begin(b)));
        Assert.Equal("/community?result=link_failed", blocked.Headers.Location?.ToString());
        server.Discord.Failure = null; server.Clock.Now = server.Clock.Now.AddMinutes(10);
        await Sync();
        Assert.DoesNotContain(FakeDiscord.Role, server.Discord.Roles);
        await server.WithDb(async db => Assert.False(await db.DiscordLinks.AnyAsync()));
        await b.Login(); await Link(b);
    }

    [Fact]
    public async Task Cross_account_reads_or_disconnect_cannot_touch_other_link()
    {
        using var a = await New(); using var b = await New(); await Link(a);
        Assert.DoesNotContain(server.Discord.UserId, await b.Browser.GetStringAsync("/community?accountId=" + a.AccountId));
        await TestServer.Form(b.Browser, "/community/disconnect", new() { ["accountId"] = a.AccountId.ToString() }, "/community");
        await server.WithDb(async db => Assert.Null((await db.DiscordLinks.SingleAsync()).DisconnectRequestedAt));
    }

    [Fact]
    public async Task Rate_limits_back_off_across_links_without_changing_licensing()
    {
        using var c = await New(); await Pay(c); await Link(c);
        server.Discord.Failure = HttpStatusCode.TooManyRequests;
        await Sync(); var calls = server.Discord.Calls;
        Assert.False(await Sync()); Assert.Equal(calls, server.Discord.Calls); Assert.True(await Paid(c));
        await server.WithDb(async db => { var link = await db.DiscordLinks.SingleAsync(); Assert.Equal("rate_limited", link.Status); Assert.True(link.NextAttemptAt >= server.Clock.Now.AddSeconds(120)); });
        server.Discord.Failure = null; server.Clock.Now = server.Clock.Now.AddMinutes(3); await Sync();
        Assert.Contains(FakeDiscord.Role, server.Discord.Roles);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public async Task Missing_members_and_pending_rules_never_receive_a_role(bool pending)
    {
        using var c = await New(); await Pay(c); await Link(c);
        server.Discord.Member = pending; server.Discord.Pending = pending;
        await Sync(); Assert.Equal(0, server.Discord.Writes);
        server.Discord.Member = true; server.Discord.Pending = false; server.Clock.Now = server.Clock.Now.AddMinutes(2);
        await Sync(); Assert.Contains(FakeDiscord.Role, server.Discord.Roles);
    }

    [Theory]
    [InlineData("8", false)] // Administrator
    [InlineData("268435456", false)] // Manage Roles
    [InlineData("0", true)] // Integration-managed role
    public async Task Unsafe_roles_cannot_be_granted(string permissions, bool managed)
    {
        using var c = await New(); await Pay(c); await Link(c);
        server.Discord.Permissions = permissions; server.Discord.ManagedRole = managed;
        await Sync(); Assert.Equal(0, server.Discord.Writes);
        await server.WithDb(async db => Assert.Equal("unsafe_subscriber_role", (await db.DiscordLinks.SingleAsync()).Status));
    }

    [Fact]
    public async Task Permission_or_unknown_guild_errors_do_not_claim_cleanup_succeeded()
    {
        using var c = await New(); await Link(c);
        await TestServer.Form(c.Browser, "/community/disconnect", new(), "/community");
        server.Discord.UnknownGuild = true;
        await Sync();
        await server.WithDb(async db => Assert.Single(await db.DiscordLinks.ToListAsync()));
        server.Discord.UnknownGuild = false; server.Discord.Failure = HttpStatusCode.Forbidden;
        server.Clock.Now = server.Clock.Now.AddMinutes(2); await Sync();
        await server.WithDb(async db => Assert.Equal("bot_permissions", (await db.DiscordLinks.SingleAsync()).Status));
    }

    [Fact]
    public async Task Configuration_change_cleans_old_role_before_forgetting_target()
    {
        using var c = await New(); await Pay(c); await Link(c); await Sync();
        server.Services.GetRequiredService<DiscordOptions>().SubscriberRoleId = "100000000000000099";
        server.Clock.Now = server.Clock.Now.AddMinutes(2); await Sync();
        Assert.DoesNotContain(FakeDiscord.Role, server.Discord.Roles);
        Assert.DoesNotContain(server.Discord.Paths, x => x.EndsWith("99"));
        await server.WithDb(async db => Assert.False(await db.DiscordLinks.AnyAsync()));
    }

    [Fact]
    public async Task Concurrent_workers_apply_idempotent_role_update_only_once()
    {
        using var c = await New(); await Pay(c); await Link(c);
        await Task.WhenAll(Sync(), Sync(), Sync());
        Assert.Equal(1, server.Discord.Writes);
        Assert.Contains(FakeDiscord.OtherRole, server.Discord.Roles);
    }

    [Fact]
    public async Task Additive_community_migration_preserves_existing_paid_records()
    {
        using var c = await New(); await Pay(c);
        await server.WithDb(async db =>
        {
            var migrations = db.Database.GetMigrations().ToArray();
            var communityIndex = Array.FindIndex(migrations, x => x.EndsWith("_DiscordCommunity", StringComparison.Ordinal));
            Assert.True(communityIndex > 0, "The community migration and its predecessor must exist.");
            var migrator = db.GetService<IMigrator>();
            await migrator.MigrateAsync(migrations[communityIndex - 1]);
            Assert.True(await db.Accounts.AnyAsync(x => x.Id == c.AccountId));
            Assert.Single(await db.Entitlements.ToListAsync());
            await migrator.MigrateAsync();
            Assert.Single(await db.Subscriptions.ToListAsync());
            Assert.Empty(await db.Database.GetPendingMigrationsAsync());
        });
        Assert.True(await Paid(c));
    }
}

public sealed class DiscordDisabledTests
{
    [Fact]
    public async Task Disabled_configuration_cannot_start_oauth_or_make_outbound_calls()
    {
        var server = new TestServer(); await server.InitializeAsync();
        try
        {
            using var c = new Customer(server); await c.Create();
            Assert.Contains("not enabled", await c.Browser.GetStringAsync("/community"));
            Assert.Equal(HttpStatusCode.ServiceUnavailable, (await TestServer.Form(c.Browser, "/community/link", new() { ["acceptLinking"] = "true" }, "/support")).StatusCode);
            using var scope = server.Services.CreateScope();
            Assert.False(await scope.ServiceProvider.GetRequiredService<DiscordReconciler>().ProcessNext());
            Assert.Empty(await scope.ServiceProvider.GetRequiredService<ApolloDbContext>().DiscordLinkAttempts.ToListAsync());
        }
        finally { await ((IAsyncLifetime)server).DisposeAsync(); }
    }
}

public sealed class DiscordConfigurationTests
{
    [Theory]
    [InlineData("")]
    [InlineData("../../roles/admin")]
    [InlineData("00000000000000000")]
    [InlineData("18446744073709551616")]
    [InlineData("10000000000000000x")]
    public void Invalid_snowflakes_cannot_form_api_paths(string value) => Assert.False(DiscordOptions.Snowflake(value));

    [Theory]
    [InlineData("http://discord.gg/test")]
    [InlineData("https://attacker.example/test")]
    [InlineData("https://discord.gg/test?redirect=elsewhere")]
    [InlineData("https://user@discord.gg/test")]
    public void Unsafe_invite_configuration_fails_without_disclosing_credentials(string invite)
    {
        var config = new DiscordOptions { Enabled = true, ClientId = "100000000000000001", GuildId = FakeDiscord.Guild,
            SubscriberRoleId = FakeDiscord.Role, BotToken = "fixture-private-token", ClientSecret = "fixture-private-secret", InviteUrl = invite };
        var error = Assert.Throws<InvalidOperationException>(config.Validate);
        Assert.DoesNotContain("fixture-private", error.Message);
    }
}
