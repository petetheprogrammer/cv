using System.Net;
using System.Text.RegularExpressions;
using Apollo.Server.Diagnostics;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.DependencyInjection;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class AccountFormTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();

    private void RequireVerification(bool mailEnabled = true)
    {
        server.Services.GetRequiredService<PublicHosting>().RequireVerifiedEmail = true;
        var mail = server.Services.GetRequiredService<AccountMailOptions>();
        mail.Enabled = mailEnabled; mail.ApiKey = "fixture-only-never-send"; mail.From = "test@example.test";
    }
    private static Dictionary<string, string> Registration() => new()
    {
        ["email"] = "new@example.test", ["confirmEmail"] = "new@example.test",
        ["password"] = Customer.Password, ["confirmPassword"] = Customer.Password,
        ["acceptDiagnostics"] = "true", ["policyVersion"] = ProfilePolicy.Version,
        ["returnUrl"] = "/connect/authorize?state=preserve-me"
    };

    [Theory]
    [InlineData("confirmEmail", null)]
    [InlineData("confirmEmail", "")]
    [InlineData("confirmEmail", "different@example.test")]
    [InlineData("confirmPassword", null)]
    [InlineData("confirmPassword", "")]
    [InlineData("confirmPassword", "apollo-test-only-Password-123!")]
    [InlineData("confirmPassword", "Apollo-test-only-Password-123! ")]
    public async Task Registration_requires_matching_confirmations_on_the_server(string field, string? value)
    {
        using var browser = server.Browser();
        var fields = Registration();
        if (value is null) fields.Remove(field); else fields[field] = value;
        var response = await TestServer.Form(browser, "/account/register", fields);
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        var html = await response.Content.ReadAsStringAsync();
        Assert.Contains(field == "confirmEmail" ? "Email addresses must match" : "Passwords must match", html);
        Assert.Contains("/connect/authorize?state=preserve-me", html);
        Assert.DoesNotContain(Customer.Password, html);
        Assert.Equal(HttpStatusCode.Redirect, (await browser.GetAsync("/support")).StatusCode);
        await server.WithDb(async db =>
        {
            Assert.False(await db.Users.AnyAsync()); Assert.False(await db.Accounts.AnyAsync());
            Assert.False(await db.AccountMailEntries.AnyAsync());
        });
    }

    [Fact]
    public async Task Matching_email_uses_identity_normalization_but_password_is_not_trimmed()
    {
        using var browser = server.Browser();
        var fields = Registration(); fields["email"] = "  New@Example.test  "; fields["confirmEmail"] = "NEW@example.TEST";
        fields["password"] = fields["confirmPassword"] = Customer.Password + " "; fields["returnUrl"] = "/support";
        Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(browser, "/account/register", fields)).StatusCode);
        await server.WithDb(async db => Assert.Equal("New@Example.test", (await db.Users.SingleAsync()).Email));
        using var fresh = server.Browser();
        var login = await TestServer.Form(fresh, "/account/login", new() { ["email"] = "new@example.test", ["password"] = Customer.Password });
        Assert.Contains("Email or password is incorrect", await login.Content.ReadAsStringAsync());
        login = await TestServer.Form(fresh, "/account/login", new() { ["email"] = "new@example.test", ["password"] = Customer.Password + " " });
        Assert.Equal(HttpStatusCode.Redirect, login.StatusCode);
    }

    [Fact]
    public async Task Correct_unverified_login_queues_mail_respects_cooldown_and_verified_login_continues()
    {
        using var customer = new Customer(server); await customer.Create(); RequireVerification();
        using var browser = server.Browser();
        var fields = new Dictionary<string, string> { ["email"] = customer.Email, ["password"] = Customer.Password };
        var response = await TestServer.Form(browser, "/account/login", fields);
        var html = await response.Content.ReadAsStringAsync();
        Assert.Contains("Please verify your email", html); Assert.Contains("A verification email is on its way", html);
        Assert.DoesNotContain("account-confirmation", html);
        Assert.Equal(HttpStatusCode.Redirect, (await browser.GetAsync("/support")).StatusCode);
        await server.WithDb(async db => { Assert.Equal(1, await db.AccountMailEntries.CountAsync()); Assert.False((await db.Users.FindAsync(customer.AccountId))!.EmailConfirmed); });
        response = await TestServer.Form(browser, "/account/login", fields);
        Assert.Contains("recently requested", await response.Content.ReadAsStringAsync());
        await server.WithDb(async db => Assert.Equal(1, await db.AccountMailEntries.CountAsync()));
        server.Clock.Now = server.Clock.Now.AddMinutes(3);
        await TestServer.Form(browser, "/account/login", fields);
        await server.WithDb(async db => { Assert.Equal(2, await db.AccountMailEntries.CountAsync()); (await db.Users.FindAsync(customer.AccountId))!.EmailConfirmed = true; await db.SaveChangesAsync(); });
        response = await TestServer.Form(browser, "/account/login", fields);
        Assert.Equal(HttpStatusCode.Redirect, response.StatusCode); Assert.Equal("/support", response.Headers.Location!.OriginalString);
        Assert.Equal(HttpStatusCode.OK, (await browser.GetAsync("/support")).StatusCode);
        await server.WithDb(async db => Assert.Equal(2, await db.AccountMailEntries.CountAsync()));
    }

    [Fact]
    public async Task Wrong_unknown_locked_and_disabled_accounts_do_not_trigger_verification_mail()
    {
        using var customer = new Customer(server); await customer.Create(); RequireVerification();
        using var browser = server.Browser();
        async Task<string> Attempt(string email, string password)
        {
            var html = await (await TestServer.Form(browser, "/account/login", new() { ["email"] = email, ["password"] = password })).Content.ReadAsStringAsync();
            return Regex.Replace(html, "(name=\"__RequestVerificationToken\"[^>]*value=\")[^\"]*(\")", "$1[antiforgery]$2");
        }
        var unknown = await Attempt("missing@example.test", Customer.Password);
        Assert.Contains("Email or password is incorrect", unknown);
        for (var attempt = 0; attempt < 5; attempt++)
            Assert.Equal(unknown, await Attempt(customer.Email, "Wrong-password-123!"));
        Assert.Equal(unknown, await Attempt(customer.Email, Customer.Password));
        await server.WithDb(async db =>
        {
            Assert.False(await db.AccountMailEntries.AnyAsync());
            (await db.Users.FindAsync(customer.AccountId))!.LockoutEnd = null;
            (await db.Accounts.FindAsync(customer.AccountId))!.DisabledAt = server.Clock.Now;
            await db.SaveChangesAsync();
        });
        await Attempt(customer.Email, Customer.Password);
        await server.WithDb(async db => Assert.False(await db.AccountMailEntries.AnyAsync()));
    }

    [Fact]
    public async Task Public_registration_requests_verification_without_signing_in()
    {
        RequireVerification(); using var browser = server.Browser();
        var response = await TestServer.Form(browser, "/account/register", Registration());
        var html = await response.Content.ReadAsStringAsync();
        Assert.Contains("Please verify your email", html); Assert.Contains("A verification email is on its way", html);
        Assert.DoesNotContain(Customer.Password, html);
        Assert.Equal(HttpStatusCode.Redirect, (await browser.GetAsync("/support")).StatusCode);
        await server.WithDb(async db => { Assert.Single(await db.AccountMailEntries.ToListAsync()); Assert.False((await db.Users.SingleAsync()).EmailConfirmed); });
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public async Task Unavailable_mail_does_not_claim_it_was_sent_or_grant_access(bool quotaReached)
    {
        using var customer = new Customer(server); await customer.Create(); RequireVerification(quotaReached);
        if (quotaReached)
        {
            server.Services.GetRequiredService<AccountMailOptions>().DailyLimit = 1;
            await server.WithDb(async db => { db.AccountMailEntries.Add(new() { AccountId = customer.AccountId, CreatedAt = server.Clock.Now.AddMinutes(-3), Kind = "confirm", ProtectedMessage = "inert" }); await db.SaveChangesAsync(); });
        }
        using var browser = server.Browser();
        var response = await TestServer.Form(browser, "/account/login", new() { ["email"] = customer.Email, ["password"] = Customer.Password });
        var html = WebUtility.HtmlDecode(await response.Content.ReadAsStringAsync());
        Assert.Contains("couldn't send a verification email right now", html);
        Assert.DoesNotContain("on its way", html);
        Assert.Equal(HttpStatusCode.Redirect, (await browser.GetAsync("/support")).StatusCode);
        await server.WithDb(async db => Assert.Equal(quotaReached ? 1 : 0, await db.AccountMailEntries.CountAsync(x => x.AccountId == customer.AccountId)));
    }
}
