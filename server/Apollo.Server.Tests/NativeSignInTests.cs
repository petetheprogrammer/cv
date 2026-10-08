using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using Apollo.Server.Diagnostics;
using Apollo.Server.Security;
using Microsoft.AspNetCore.WebUtilities;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class NativeSignInTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private static string Hidden(string html, string name)
    {
        var match = Regex.Match(html, $"name=\"{name}\"[^>]*value=\"([^\"]*)\"");
        Assert.True(match.Success, "Required hidden form field is missing.");
        return WebUtility.HtmlDecode(match.Groups[1].Value);
    }
    private static void AssertPending(string html)
    {
        Assert.DoesNotContain("account-confirmation", html);
        Assert.DoesNotContain("Browser sign-in is complete", html);
        Assert.DoesNotContain("<nav>", html);
    }

    [Fact]
    public async Task Existing_browser_cookie_requires_clear_native_login_and_preserves_the_entire_PKCE_handoff()
    {
        using var c = new Customer(server);
        await c.Create(); // An existing website session is the reported regression.
        var verifier = WebEncoders.Base64UrlEncode(RandomNumberGenerator.GetBytes(32));
        var state = WebEncoders.Base64UrlEncode(RandomNumberGenerator.GetBytes(32));
        var authorize = QueryHelpers.AddQueryString("/connect/authorize", new Dictionary<string, string?>
        {
            ["client_id"] = "apollo-desktop", ["response_type"] = "code", ["scope"] = "openid apollo offline_access",
            ["state"] = state, ["redirect_uri"] = "http://127.0.0.1:52891/callback", ["prompt"] = "login",
            ["code_challenge_method"] = "S256", ["code_challenge"] = WebEncoders.Base64UrlEncode(SHA256.HashData(Encoding.ASCII.GetBytes(verifier))),
            ["device_key"] = DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo())
        });
        var start = await c.Browser.GetAsync(authorize);
        Assert.Equal(HttpStatusCode.Redirect, start.StatusCode);
        Assert.Contains("/account/login?", start.Headers.Location!.OriginalString);
        var html = await c.Browser.GetStringAsync(start.Headers.Location);
        AssertPending(html);
        Assert.Contains("Connect the Apollo app", html);
        Assert.Contains("Sign in and connect Apollo", html);
        var destination = Hidden(html, "returnUrl");
        var expectedQuery = QueryHelpers.ParseQuery(new Uri(new Uri("https://localhost"), authorize).Query);
        expectedQuery.Remove("prompt");
        var actualQuery = QueryHelpers.ParseQuery(new Uri(new Uri("https://localhost"), destination).Query);
        Assert.Equal(expectedQuery.Count, actualQuery.Count);
        foreach (var pair in expectedQuery) Assert.Equal(pair.Value.ToString(), actualQuery[pair.Key].ToString());
        Assert.StartsWith("/connect/authorize?", destination);
        var fields = new Dictionary<string, string>
        {
            ["email"] = c.Email, ["password"] = "Wrong-fixture-password-123!", ["returnUrl"] = destination,
            ["__RequestVerificationToken"] = Hidden(html, "__RequestVerificationToken")
        };
        // Submit the actual rendered form, not a separate login helper that drops returnUrl.
        var invalid = await c.Browser.PostAsync("/account/login", new FormUrlEncodedContent(fields));
        Assert.Equal(HttpStatusCode.OK, invalid.StatusCode);
        var invalidHtml = await invalid.Content.ReadAsStringAsync();
        AssertPending(invalidHtml);
        Assert.Contains("Email or password is incorrect", invalidHtml);
        Assert.Equal(destination, Hidden(invalidHtml, "returnUrl"));
        fields["password"] = Customer.Password;
        fields["__RequestVerificationToken"] = Hidden(invalidHtml, "__RequestVerificationToken");
        var loggedIn = await c.Browser.PostAsync("/account/login", new FormUrlEncodedContent(fields));
        Assert.Equal(destination, await TestServer.NativeContinuation(loggedIn));
        var callback = await c.Browser.GetAsync(destination);
        Assert.Equal(HttpStatusCode.Redirect, callback.StatusCode);
        Assert.Equal("http://127.0.0.1:52891/callback", callback.Headers.Location!.GetLeftPart(UriPartial.Path));
        var query = QueryHelpers.ParseQuery(callback.Headers.Location.Query);
        Assert.Equal(state, query["state"].ToString());
        Assert.False(query.ContainsKey("error"));
        var exchange = new Dictionary<string, string>
        {
            ["client_id"] = "apollo-desktop", ["grant_type"] = "authorization_code", ["code"] = query["code"].ToString(),
            ["code_verifier"] = verifier, ["redirect_uri"] = "http://127.0.0.1:52891/callback"
        };
        var tokens = await c.Api.PostAsync("/connect/token", new FormUrlEncodedContent(exchange));
        Assert.Equal(HttpStatusCode.OK, tokens.StatusCode);
        var body = await tokens.Content.ReadFromJsonAsync<JsonElement>();
        c.Token = body.GetProperty("access_token").GetString()!;
        c.Api.DefaultRequestHeaders.Authorization = new("Bearer", c.Token);
        await c.Register(); // Proof of possession with the same ephemeral test key.
        var overview = await c.Api.GetFromJsonAsync<JsonElement>("/api/account");
        Assert.Equal(c.Email, overview.GetProperty("email").GetString());
        Assert.Equal(DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo()), overview.GetProperty("deviceId").GetString());
        Assert.NotEqual(HttpStatusCode.OK, (await c.Api.PostAsync("/connect/token", new FormUrlEncodedContent(exchange))).StatusCode);
    }

    [Theory]
    [InlineData("/account/login")]
    [InlineData("/account/register")]
    [InlineData("/account/two-factor")]
    [InlineData("/account/profile")]
    public async Task Incomplete_steps_never_display_success_from_an_existing_website_cookie(string path)
    {
        using var c = new Customer(server); await c.Create();
        await server.WithDb(async db => { (await db.Accounts.SingleAsync()).DiagnosticsAcceptedAt = null; await db.SaveChangesAsync(); });
        var response = await c.Browser.GetAsync(path);
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        AssertPending(await response.Content.ReadAsStringAsync());
        await server.WithDb(async db => Assert.False(ProfilePolicy.Accepted(await db.Accounts.SingleAsync())));
    }

    [Fact]
    public async Task Website_only_session_does_not_claim_the_desktop_is_connected()
    {
        using var c = new Customer(server); await c.Create();
        var html = await c.Browser.GetStringAsync("/support");
        Assert.Contains("Signed in to the website", html);
        Assert.Contains(c.Email, html);
        Assert.Contains("does not confirm that the Apollo app is connected", html);
        Assert.DoesNotContain("Browser sign-in is complete", html);
    }

    [Theory]
    [InlineData("https://outside.invalid/connect/authorize?x=1")]
    [InlineData("//outside.invalid/connect/authorize?x=1")]
    [InlineData("/\\outside.invalid/connect/authorize?x=1")]
    public async Task Continuation_never_uses_an_external_return_URL(string returnUrl)
    {
        using var c = new Customer(server); await c.Create();
        var response = await TestServer.Form(c.Browser, "/account/login", new()
        { ["email"] = c.Email, ["password"] = Customer.Password, ["returnUrl"] = returnUrl });
        Assert.Equal(HttpStatusCode.Redirect, response.StatusCode);
        Assert.Equal("/support", response.Headers.Location!.OriginalString);
        Assert.Equal("default-src 'self'; frame-ancestors 'none'; form-action 'self'; base-uri 'none'",
            response.Headers.GetValues("Content-Security-Policy").Single());
    }
}
