using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.AspNetCore.WebUtilities;
using Apollo.Server.Data;
using Apollo.Server.Diagnostics;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Infrastructure;
using Microsoft.EntityFrameworkCore.Migrations;
using Microsoft.Extensions.DependencyInjection;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class SecurityTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    private const string Hash = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New(bool owner = false)
    {
        var customer = new Customer(server);
        await customer.Create(owner); await customer.Register();
        return customer;
    }
    private async Task Grant(Customer customer)
    {
        using var owner = await New(true);
        var result = await TestServer.Form(owner.Browser, "/owner/grants", new()
        { ["email"] = customer.Email, ["days"] = "1", ["packageSha256"] = Hash, ["version"] = "test-1" }, "/owner");
        Assert.Equal(HttpStatusCode.Redirect, result.StatusCode);
    }
    private Task<HttpResponseMessage> Lease(Customer c) => c.Send("lease", "/api/leases", new LeaseRequest(c.DeviceId, "auto-swing", Hash));
    private Task<HttpResponseMessage> Menu(Customer c) => c.Send("menu-access", "/api/menus/authorize", new MenuAccessRequest(c.DeviceId, "auto-swing", Guid.NewGuid()));

    [Fact]
    public async Task Menu_requires_entitlement_active_device_and_current_policy()
    {
        using var anonymous = server.Browser();
        Assert.Equal(HttpStatusCode.Unauthorized, (await anonymous.PostAsJsonAsync("/api/menus/authorize", new { })).StatusCode);
        using var c = await New();
        Assert.Equal(HttpStatusCode.Forbidden, (await Menu(c)).StatusCode);
        await c.Activate();
        Assert.Equal(HttpStatusCode.Forbidden, (await Menu(c)).StatusCode);
        await Grant(c);
        Assert.Equal(HttpStatusCode.OK, (await Menu(c)).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Send("menu-access", "/api/menus/authorize", new MenuAccessRequest(c.DeviceId, "custom", Guid.NewGuid()))).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Send("menu-access", "/api/menus/authorize", new MenuAccessRequest(c.DeviceId, "auto-swing", Guid.Empty))).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await c.Send("revoke-sharing", "/api/support/revoke-sharing", new { })).StatusCode);
        var denied = await Menu(c);
        Assert.Equal(HttpStatusCode.Forbidden, denied.StatusCode);
        Assert.Contains("profile_acceptance_required", await denied.Content.ReadAsStringAsync());
        Assert.Equal(HttpStatusCode.OK, (await c.Send("accept-sharing", "/api/support/accept-sharing", new { policyVersion = ProfilePolicy.Version })).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await Menu(c)).StatusCode);
        await server.WithDb(async db => { (await db.Entitlements.SingleAsync()).RevokedAt = server.Clock.Now; await db.SaveChangesAsync(); });
        Assert.Equal(HttpStatusCode.Forbidden, (await Menu(c)).StatusCode);
    }

    [Fact]
    public async Task Menu_is_signed_short_lived_and_never_execution_authority()
    {
        using var c = await New(); await c.Activate(); await Grant(c);
        var nonce = Guid.NewGuid();
        var response = await c.Send("menu-access", "/api/menus/authorize", new MenuAccessRequest(c.DeviceId, "auto-swing", nonce));
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        var menu = await response.Content.ReadFromJsonAsync<JsonElement>();
        Assert.False(menu.GetProperty("executionAllowed").GetBoolean());
        var parts = menu.GetProperty("token").GetString()!.Split('.');
        var key = await c.Api.GetFromJsonAsync<JsonElement>("/.well-known/apollo-lease-key");
        using var verifier = ECDsa.Create();
        verifier.ImportSubjectPublicKeyInfo(Convert.FromBase64String(key.GetProperty("spki").GetString()!), out _);
        Assert.True(verifier.VerifyData(System.Text.Encoding.ASCII.GetBytes(parts[0] + "." + parts[1]), Microsoft.IdentityModel.Tokens.Base64UrlEncoder.DecodeBytes(parts[2]), HashAlgorithmName.SHA256, DSASignatureFormat.IeeeP1363FixedFieldConcatenation));
        var header = JsonSerializer.Deserialize<JsonElement>(Microsoft.IdentityModel.Tokens.Base64UrlEncoder.DecodeBytes(parts[0]));
        var claims = JsonSerializer.Deserialize<JsonElement>(Microsoft.IdentityModel.Tokens.Base64UrlEncoder.DecodeBytes(parts[1]));
        Assert.Equal("apollo-menu+jwt", header.GetProperty("typ").GetString());
        Assert.Equal("apollo-settings", claims.GetProperty("aud").GetString());
        Assert.Equal(nonce, claims.GetProperty("nonce").GetGuid());
        Assert.Equal(c.AccountId, claims.GetProperty("sub").GetGuid());
        Assert.Equal(c.DeviceId, claims.GetProperty("device").GetGuid());
        Assert.Equal(server.Clock.Now.AddMinutes(5).ToUnixTimeSeconds(), claims.GetProperty("exp").GetInt64());
        Assert.False(claims.TryGetProperty("package_sha256", out _));
        await server.WithDb(async db => Assert.False(await db.RunLeases.AnyAsync()));
        var contractPath = Environment.GetEnvironmentVariable("APOLLO_TEST_CONTRACT_PATH");
        if (!string.IsNullOrEmpty(contractPath))
        {
            Assert.True(Path.IsPathFullyQualified(contractPath));
            var folder = Path.GetDirectoryName(contractPath)!; Directory.CreateDirectory(folder);
            await File.WriteAllTextAsync(Path.Combine(folder, "menu-contract.json"), JsonSerializer.Serialize(new
            {
                token = menu.GetProperty("token").GetString(), spki = key.GetProperty("spki").GetString(), issuer = "https://localhost/",
                device = c.DeviceId, deviceKey = DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo()), nonce, utc = server.Clock.Now.ToUnixTimeSeconds()
            }));
        }
        await server.WithDb(async db => { (await db.Entitlements.SingleAsync()).ExpiresAt = server.Clock.Now.AddSeconds(20); await db.SaveChangesAsync(); });
        var shortMenu = await (await Menu(c)).Content.ReadFromJsonAsync<JsonElement>();
        // PostgreSQL timestamps have microsecond precision; signed expiry uses whole seconds.
        Assert.Equal(server.Clock.Now.AddSeconds(20).ToUnixTimeSeconds(), shortMenu.GetProperty("expiresAt").GetDateTimeOffset().ToUnixTimeSeconds());
        server.Clock.Now = server.Clock.Now.AddSeconds(21);
        Assert.Equal(HttpStatusCode.Forbidden, (await Menu(c)).StatusCode);
    }

    [Fact]
    public async Task Menu_rejects_copied_tokens_wrong_devices_replay_and_transfer_wait()
    {
        using var c = await New(); await c.Activate(); await Grant(c);
        var request = new MenuAccessRequest(c.DeviceId, "auto-swing", Guid.NewGuid());
        using var otherKey = ECDsa.Create(ECCurve.NamedCurves.nistP256);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Api.PostAsJsonAsync("/api/menus/authorize", await c.Proof("menu-access", request, otherKey))).StatusCode);
        var proof = await c.Proof("menu-access", request);
        Assert.Equal(HttpStatusCode.OK, (await c.Api.PostAsJsonAsync("/api/menus/authorize", proof)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Api.PostAsJsonAsync("/api/menus/authorize", proof)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Send("menu-access", "/api/menus/authorize", request with { DeviceId = Guid.NewGuid() })).StatusCode);
        using var second = new Customer(server) { Email = c.Email }; await second.Login(); await second.Register();
        Assert.Equal(HttpStatusCode.Forbidden, (await Menu(second)).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await Lease(c)).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await second.Send("transfer", "/api/devices/transfer", new DeviceAction(second.DeviceId))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Menu(c)).StatusCode);
        Assert.Equal(HttpStatusCode.Conflict, (await Menu(second)).StatusCode);
    }

    [Fact]
    public async Task Menu_does_not_use_a_stale_or_client_supplied_ip_as_device_identity()
    {
        using var c = await New(); await c.Activate(); await Grant(c);
        await server.WithDb(async db => { (await db.DeviceRegistrations.SingleAsync(x => x.Id == c.DeviceId)).LastIp = "192.0.2.123"; await db.SaveChangesAsync(); });
        c.Api.DefaultRequestHeaders.Add("X-Forwarded-For", "198.51.100.99");
        Assert.Equal(HttpStatusCode.OK, (await Menu(c)).StatusCode);
        await server.WithDb(async db => {
            var device = await db.DeviceRegistrations.SingleAsync(x => x.Id == c.DeviceId);
            Assert.NotEqual("192.0.2.123", device.LastIp); Assert.NotEqual("198.51.100.99", device.LastIp);
        });
    }
    private TechnicalProfile Profile(Customer c) => new(1, c.DeviceId, server.Clock.Now,
        "Windows 11", "26100", "x64", "Test CPU", 16L << 30, "Test GPU", "123", "unknown", "test=1",
        "0.1-test", "auto-swing", "test-1", "unknown", "unknown", "unknown", "unknown", "unknown", "unknown", "disconnected",
        [@"C:\Users\test-person\Apollo\models\test.onnx"], [new("CAPTURE_UNAVAILABLE", "capture", server.Clock.Now)]);

    [Fact]
    public async Task Anonymous_and_customers_cannot_use_owner_endpoints()
    {
        using var anonymous = server.Browser();
        Assert.Equal(HttpStatusCode.Unauthorized, (await anonymous.GetAsync("/api/account")).StatusCode);
        using var c = await New();
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Browser.GetAsync("/owner")).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Browser.PostAsync("/support/tickets", new FormUrlEncodedContent(new Dictionary<string, string>()))).StatusCode);
    }

    [Fact]
    public async Task Registration_requires_disclosed_consent()
    {
        using var browser = server.Browser();
        var result = await TestServer.Form(browser, "/account/register", new() { ["email"] = "no-consent@example.test", ["password"] = Customer.Password });
        Assert.Equal(HttpStatusCode.BadRequest, result.StatusCode);
        await server.WithDb(async db => Assert.False(await db.Accounts.AnyAsync()));
    }

    [Fact]
    public async Task Registration_keeps_explicit_consent_and_signs_in_without_repeating_the_password()
    {
        using var browser = server.Browser();
        var page = await browser.GetStringAsync("/account/register");
        Assert.Contains("<details>", page);
        Assert.Contains("name=\"acceptDiagnostics\"", page);
        Assert.DoesNotMatch("<input[^>]*type=\"checkbox\"[^>]*checked", page);
        var response = await TestServer.Form(browser, "/account/register", new()
        {
            ["email"] = "new-customer@example.test", ["confirmEmail"] = "new-customer@example.test", ["password"] = Customer.Password, ["confirmPassword"] = Customer.Password,
            ["acceptDiagnostics"] = "true", ["policyVersion"] = ProfilePolicy.Version,
            ["returnUrl"] = "https://outside.invalid/"
        });
        Assert.Equal(HttpStatusCode.Redirect, response.StatusCode);
        Assert.Equal("/support", response.Headers.Location!.OriginalString);
        Assert.Equal(HttpStatusCode.OK, (await browser.GetAsync("/support")).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await browser.GetAsync("/owner")).StatusCode);
        var support = await browser.GetStringAsync("/support");
        Assert.DoesNotContain("Accept policy and enable sharing", support);
        await server.WithDb(async db =>
        {
            var account = await db.Accounts.SingleAsync();
            Assert.Equal(AccountRole.Customer, account.Role);
            Assert.True(ProfilePolicy.Accepted(account));
            Assert.False(await db.DiagnosticReports.AnyAsync());
        });
    }

    [Fact]
    public async Task Profile_gate_preserves_pkce_and_does_not_accept_on_get_or_repeat_current_acceptance()
    {
        using var c = await New();
        await server.WithDb(async db => { (await db.Accounts.SingleAsync()).DiagnosticsPolicyVersion = "apollo-profile/1"; await db.SaveChangesAsync(); });
        var verifier = WebEncoders.Base64UrlEncode(RandomNumberGenerator.GetBytes(32));
        var challenge = WebEncoders.Base64UrlEncode(SHA256.HashData(System.Text.Encoding.ASCII.GetBytes(verifier)));
        var authorization = "/connect/authorize?client_id=apollo-desktop&response_type=code&scope=openid%20apollo%20offline_access&state=preserved-state&redirect_uri="
            + Uri.EscapeDataString("http://127.0.0.1:52891/callback") + "&code_challenge_method=S256&code_challenge=" + challenge + "&device_key=" + DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo());
        var gated = await c.Browser.GetAsync(authorization);
        Assert.Equal(HttpStatusCode.Redirect, gated.StatusCode);
        var gate = gated.Headers.Location!.OriginalString;
        Assert.StartsWith("/account/profile?", gate);
        var destination = QueryHelpers.ParseQuery(new Uri(new Uri("https://localhost"), gate).Query)["returnUrl"].ToString();
        Assert.Equal(authorization, destination);
        Assert.Equal(HttpStatusCode.OK, (await c.Browser.GetAsync(gate)).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await c.Browser.GetAsync("/account/technical-profile")).StatusCode);
        await server.WithDb(async db => Assert.False(ProfilePolicy.Accepted(await db.Accounts.SingleAsync())));
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Browser.PostAsync("/account/profile", new FormUrlEncodedContent(new Dictionary<string,string> { ["acceptDiagnostics"] = "true", ["policyVersion"] = ProfilePolicy.Version }))).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await TestServer.Form(c.Browser, "/account/profile", new() { ["policyVersion"] = ProfilePolicy.Version }, gate)).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await TestServer.Form(c.Browser, "/account/profile", new() { ["acceptDiagnostics"] = "true", ["policyVersion"] = "apollo-profile/1" }, gate)).StatusCode);
        var accepted = await TestServer.Form(c.Browser, "/account/profile", new() { ["acceptDiagnostics"] = "true", ["policyVersion"] = ProfilePolicy.Version, ["returnUrl"] = destination }, gate);
        Assert.Equal(authorization, await TestServer.NativeContinuation(accepted));
        var authorized = await c.Browser.GetAsync(authorization);
        Assert.Equal(HttpStatusCode.Redirect, authorized.StatusCode);
        var callback = QueryHelpers.ParseQuery(authorized.Headers.Location!.Query);
        Assert.Equal("preserved-state", callback["state"].ToString());
        var token = await c.Api.PostAsync("/connect/token", new FormUrlEncodedContent(new Dictionary<string,string>
        { ["client_id"] = "apollo-desktop", ["grant_type"] = "authorization_code", ["code"] = callback["code"].ToString(), ["code_verifier"] = verifier, ["redirect_uri"] = "http://127.0.0.1:52891/callback" }));
        Assert.Equal(HttpStatusCode.OK, token.StatusCode);
        var repeated = await c.Browser.GetAsync("/account/profile?returnUrl=https%3A%2F%2Foutside.invalid");
        Assert.Equal(HttpStatusCode.Redirect, repeated.StatusCode);
        Assert.Equal("/support", repeated.Headers.Location!.OriginalString);
        await server.WithDb(async db =>
        {
            Assert.True(ProfilePolicy.Accepted(await db.Accounts.SingleAsync()));
            Assert.Equal(1, await db.AdminAuditEvents.CountAsync(x => x.Action == "sharing.accept"));
            Assert.False(await db.DiagnosticReports.AnyAsync());
        });
    }

    [Fact]
    public async Task Withdrawn_profile_is_not_reenabled_by_login_or_visiting_disclosure()
    {
        using var c = await New();
        Assert.Equal(HttpStatusCode.OK, (await c.Send("revoke-sharing", "/api/support/revoke-sharing", new { })).StatusCode);
        var login = await TestServer.Form(c.Browser, "/account/login", new() { ["email"] = c.Email, ["password"] = Customer.Password });
        Assert.Equal(HttpStatusCode.Redirect, login.StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await c.Browser.GetAsync("/account/profile")).StatusCode);
        await c.Browser.GetAsync("/account/technical-profile");
        await server.WithDb(async db => Assert.Null((await db.Accounts.SingleAsync()).DiagnosticsAcceptedAt));
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Send("profile", "/api/support/profiles", Profile(c))).StatusCode);
    }

    [Fact]
    public async Task First_time_registration_preserves_native_PKCE_sign_in_and_validation_errors()
    {
        using var c = new Customer(server);
        var verifier = Microsoft.IdentityModel.Tokens.Base64UrlEncoder.Encode(RandomNumberGenerator.GetBytes(32));
        var challenge = Microsoft.IdentityModel.Tokens.Base64UrlEncoder.Encode(SHA256.HashData(System.Text.Encoding.ASCII.GetBytes(verifier)));
        var authorize = QueryHelpers.AddQueryString("/connect/authorize", new Dictionary<string, string?>
        {
            ["client_id"] = "apollo-desktop", ["response_type"] = "code", ["scope"] = "openid apollo offline_access",
            ["state"] = "new-account-state", ["redirect_uri"] = "http://127.0.0.1:52891/callback",
            ["code_challenge_method"] = "S256", ["code_challenge"] = challenge,
            ["device_key"] = DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo())
        });
        var start = await c.Browser.GetAsync(authorize);
        Assert.Equal(HttpStatusCode.Redirect, start.StatusCode);
        var loginHtml = await c.Browser.GetStringAsync(start.Headers.Location);
        var registerLink = Regex.Match(loginHtml, "href=\"([^\"]*account/register[^\"]*)\"");
        Assert.True(registerLink.Success, "Native login must link to account creation.");
        var registerUrl = WebUtility.HtmlDecode(registerLink.Groups[1].Value);
        var registerHtml = await c.Browser.GetStringAsync(registerUrl);
        static string ReturnUrl(string html) => WebUtility.HtmlDecode(Regex.Match(html, "name=\"returnUrl\" value=\"([^\"]*)\"").Groups[1].Value);
        Assert.Equal(authorize, ReturnUrl(registerHtml));
        var fields = new Dictionary<string, string>
        {
            ["email"] = c.Email, ["confirmEmail"] = c.Email, ["password"] = "weak", ["confirmPassword"] = "weak", ["acceptDiagnostics"] = "true", ["returnUrl"] = ReturnUrl(registerHtml), ["policyVersion"] = ProfilePolicy.Version
        };
        var invalid = await TestServer.Form(c.Browser, "/account/register", fields, registerUrl);
        Assert.Equal(HttpStatusCode.OK, invalid.StatusCode);
        Assert.Equal(authorize, ReturnUrl(await invalid.Content.ReadAsStringAsync()));
        fields["password"] = Customer.Password;
        fields["confirmPassword"] = Customer.Password;
        var registered = await TestServer.Form(c.Browser, "/account/register", fields, registerUrl);
        // Successful signup now establishes the authenticated session directly.
        // Preserve the original full PKCE destination, state and verifier checks.
        Assert.Equal(authorize, await TestServer.NativeContinuation(registered));
        var callback = await c.Browser.GetAsync(authorize);
        Assert.Equal(HttpStatusCode.Redirect, callback.StatusCode);
        Assert.Equal("127.0.0.1", callback.Headers.Location!.Host);
        var query = QueryHelpers.ParseQuery(callback.Headers.Location.Query);
        Assert.Equal("new-account-state", query["state"].ToString());
        var tokens = await c.Api.PostAsync("/connect/token", new FormUrlEncodedContent(new Dictionary<string, string>
        {
            ["client_id"] = "apollo-desktop", ["grant_type"] = "authorization_code", ["code"] = query["code"].ToString(),
            ["code_verifier"] = verifier, ["redirect_uri"] = "http://127.0.0.1:52891/callback"
        }));
        Assert.Equal(HttpStatusCode.OK, tokens.StatusCode);
        Assert.False(string.IsNullOrEmpty((await tokens.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("access_token").GetString()));
    }

    [Theory]
    [InlineData("https://attacker.example/")]
    [InlineData("//attacker.example/")]
    [InlineData("/\\attacker.example/")]
    public async Task Registration_and_login_reject_external_return_urls(string returnUrl)
    {
        using var c = new Customer(server);
        var page = QueryHelpers.AddQueryString("/account/register", "returnUrl", returnUrl);
        Assert.Contains("name=\"returnUrl\" value=\"/support\"", await c.Browser.GetStringAsync(page));
        var registered = await TestServer.Form(c.Browser, "/account/register", new()
        {
            ["email"] = c.Email, ["confirmEmail"] = c.Email, ["password"] = Customer.Password, ["confirmPassword"] = Customer.Password, ["acceptDiagnostics"] = "true", ["returnUrl"] = returnUrl, ["policyVersion"] = ProfilePolicy.Version
        }, page);
        Assert.Equal(HttpStatusCode.Redirect, registered.StatusCode);
        var location = new Uri(c.Browser.BaseAddress!, registered.Headers.Location!);
        Assert.Equal("localhost", location.Host);
        Assert.Equal("/support", location.AbsolutePath);
        Assert.Empty(location.Query);
        var login = await TestServer.Form(c.Browser, "/account/login", new()
        {
            ["email"] = c.Email, ["password"] = Customer.Password, ["returnUrl"] = returnUrl
        });
        Assert.Equal(HttpStatusCode.Redirect, login.StatusCode);
        Assert.Equal("/support", login.Headers.Location!.ToString());
    }

    [Fact]
    public async Task PKCE_rejects_wrong_verifier_and_redeemed_code()
    {
        using var c = await New();
        var verifier = Microsoft.IdentityModel.Tokens.Base64UrlEncoder.Encode(RandomNumberGenerator.GetBytes(32));
        var code = await c.Authorize(verifier);
        Task<HttpResponseMessage> Exchange(string v) => c.Api.PostAsync("/connect/token", new FormUrlEncodedContent(new Dictionary<string, string>
        { ["client_id"] = "apollo-desktop", ["grant_type"] = "authorization_code", ["code"] = code, ["code_verifier"] = v, ["redirect_uri"] = "http://127.0.0.1:52891/callback" }));
        Assert.Equal(HttpStatusCode.BadRequest, (await Exchange(new string('z', 43))).StatusCode);
        // A failed verifier can consume the code; use a fresh authorization.
        code = await c.Authorize(verifier);
        Assert.Equal(HttpStatusCode.OK, (await Exchange(verifier)).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await Exchange(verifier)).StatusCode);
    }

    [Fact]
    public async Task Copied_token_wrong_key_payload_tampering_and_replay_are_rejected()
    {
        using var c = await New();
        using var attacker = ECDsa.Create(ECCurve.NamedCurves.nistP256);
        var payload = new DeviceAction(c.DeviceId);
        var wrong = await c.Proof("activate", payload, attacker);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Api.PostAsJsonAsync("/api/devices/activate", wrong)).StatusCode);
        var valid = await c.Proof("activate", payload);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Api.PostAsJsonAsync("/api/devices/activate", valid with { Payload = JsonSerializer.Serialize(new DeviceAction(Guid.NewGuid()), DeviceProof.Json) })).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await c.Api.PostAsJsonAsync("/api/devices/activate", valid)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Api.PostAsJsonAsync("/api/devices/activate", valid)).StatusCode);
    }

    [Fact]
    public async Task Refresh_tokens_rotate_and_replay_is_rejected()
    {
        using var c = await New();
        Task<HttpResponseMessage> Refresh() => c.Api.PostAsync("/connect/token", new FormUrlEncodedContent(new Dictionary<string,string>
        { ["client_id"] = "apollo-desktop", ["grant_type"] = "refresh_token", ["refresh_token"] = c.RefreshToken }));
        var response = await Refresh(); Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        Assert.NotEqual(c.RefreshToken, (await response.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("refresh_token").GetString());
        Assert.Equal(HttpStatusCode.BadRequest, (await Refresh()).StatusCode);
    }

    [Fact]
    public async Task Challenge_expires_and_account_disable_invalidates_token()
    {
        using var c = await New();
        var proof = await c.Proof("activate", new DeviceAction(c.DeviceId));
        server.Clock.Now = server.Clock.Now.AddMinutes(3);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Api.PostAsJsonAsync("/api/devices/activate", proof)).StatusCode);
        await server.WithDb(async db => { (await db.Accounts.SingleAsync(x => x.Id == c.AccountId)).DisabledAt = server.Clock.Now; await db.SaveChangesAsync(); });
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Api.GetAsync("/api/account")).StatusCode);
    }

    [Fact]
    public async Task Lease_is_signed_package_bound_and_clipped_to_entitlement_expiry()
    {
        using var c = await New(); await c.Activate();
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(c)).StatusCode);
        await Grant(c);
        await server.WithDb(async db => { (await db.Entitlements.SingleAsync()).ExpiresAt = server.Clock.Now.AddSeconds(60); await db.SaveChangesAsync(); });
        var response = await Lease(c); Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        var lease = await response.Content.ReadFromJsonAsync<JsonElement>();
        var parts = lease.GetProperty("token").GetString()!.Split('.');
        var key = await c.Api.GetFromJsonAsync<JsonElement>("/.well-known/apollo-lease-key");
        using var verifier = ECDsa.Create();
        verifier.ImportSubjectPublicKeyInfo(Convert.FromBase64String(key.GetProperty("spki").GetString()!), out _);
        Assert.True(verifier.VerifyData(System.Text.Encoding.ASCII.GetBytes(parts[0] + "." + parts[1]), Microsoft.IdentityModel.Tokens.Base64UrlEncoder.DecodeBytes(parts[2]), HashAlgorithmName.SHA256, DSASignatureFormat.IeeeP1363FixedFieldConcatenation));
        var claims = JsonSerializer.Deserialize<JsonElement>(Microsoft.IdentityModel.Tokens.Base64UrlEncoder.DecodeBytes(parts[1]));
        Assert.Equal(Hash, claims.GetProperty("package_sha256").GetString());
        Assert.Equal(c.DeviceId.ToString(), claims.GetProperty("device").GetString());
        Assert.Equal(server.Clock.Now.AddSeconds(60).ToUnixTimeSeconds(), claims.GetProperty("exp").GetInt64());
        var contractPath = Environment.GetEnvironmentVariable("APOLLO_TEST_CONTRACT_PATH");
        if (!string.IsNullOrEmpty(contractPath))
        {
            Assert.True(Path.IsPathFullyQualified(contractPath), "Contract evidence needs an absolute workspace path.");
            Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(contractPath))!);
            await File.WriteAllTextAsync(contractPath, JsonSerializer.Serialize(new
            {
                token = lease.GetProperty("token").GetString(), spki = key.GetProperty("spki").GetString(),
                issuer = "https://localhost/", device = c.DeviceId, deviceKey = DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo()),
                hash = Hash, utc = server.Clock.Now.ToUnixTimeSeconds()
            }));
        }
        server.Clock.Now = server.Clock.Now.AddSeconds(61);
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(c)).StatusCode);
    }

    [Fact]
    public async Task Concurrent_activation_is_serialized_and_transfer_waits_for_offline_lease()
    {
        using var a = await New();
        using var b = new Customer(server) { Email = a.Email }; await b.Login(); await b.Register();
        var results = await Task.WhenAll(a.Send("activate", "/api/devices/activate", new DeviceAction(a.DeviceId)), b.Send("activate", "/api/devices/activate", new DeviceAction(b.DeviceId)));
        Assert.Single(results, x => x.StatusCode == HttpStatusCode.OK);
        Assert.Single(results, x => x.StatusCode == HttpStatusCode.Conflict);
        var first = results[0].StatusCode == HttpStatusCode.OK ? a : b; var second = first == a ? b : a;
        await Grant(first); Assert.Equal(HttpStatusCode.OK, (await Lease(first)).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await second.Send("transfer", "/api/devices/transfer", new DeviceAction(second.DeviceId))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(first)).StatusCode);
        Assert.Equal(HttpStatusCode.Conflict, (await Lease(second)).StatusCode);
        server.Clock.Now = server.Clock.Now.AddMinutes(16);
        Assert.Equal(HttpStatusCode.OK, (await Lease(second)).StatusCode);
        await server.WithDb(async db => Assert.Equal(1, await db.DeviceAssignments.CountAsync()));
    }

    [Fact]
    public async Task Reports_are_redacted_attached_owned_audited_and_deleted_on_revocation()
    {
        using var c = await New(); using var other = await New(); using var owner = await New(true);
        Assert.Equal(HttpStatusCode.OK, (await c.Send("profile", "/api/support/profiles", Profile(c) with { DependencyVersions = "token=secret123 test@example.com" })).StatusCode);
        var ticket = await c.Send("ticket", "/api/support/tickets", new TicketRequest("Help", "CAPTURE_UNAVAILABLE"));
        Assert.Equal(HttpStatusCode.OK, ticket.StatusCode);
        var id = (await ticket.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("id").GetGuid();
        Assert.Equal(HttpStatusCode.NotFound, (await other.Browser.GetAsync($"/support/tickets/{id}")).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await c.Browser.GetAsync($"/support/tickets/{id}")).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await owner.Browser.GetAsync($"/support/tickets/{id}")).StatusCode);
        await server.WithDb(async db =>
        {
            var report = await db.DiagnosticReports.SingleAsync();
            Assert.DoesNotContain("secret123", report.ProfileJson); Assert.DoesNotContain("test-person", report.ProfileJson);
            Assert.Contains("%USERPROFILE%", report.ProfileJson);
            Assert.Equal(report.Id, (await db.SupportTickets.SingleAsync()).ReportId);
            Assert.True(await db.AdminAuditEvents.AnyAsync(x => x.Action == "support.read"));
        });
        Assert.Equal(HttpStatusCode.OK, (await c.Send("revoke-sharing", "/api/support/revoke-sharing", new { })).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Send("profile", "/api/support/profiles", Profile(c))).StatusCode);
        await server.WithDb(async db => { Assert.False(await db.DiagnosticReports.AnyAsync()); Assert.Null((await db.SupportTickets.SingleAsync()).ReportId); });
    }

    [Fact]
    public async Task Concurrent_transfers_enforce_cooldown_under_account_lock()
    {
        using var a = await New(); await a.Activate();
        using var b = new Customer(server) { Email = a.Email }; await b.Login(); await b.Register();
        using var c = new Customer(server) { Email = a.Email }; await c.Login(); await c.Register();
        server.Services.GetRequiredService<SecurityOptions>().TransferCooldownSeconds = 86400;
        await server.WithDb(async db => { (await db.DeviceAssignments.SingleAsync()).AssignedAt = server.Clock.Now.AddDays(-2); await db.SaveChangesAsync(); });
        var results = await Task.WhenAll(b.Send("transfer", "/api/devices/transfer", new DeviceAction(b.DeviceId)), c.Send("transfer", "/api/devices/transfer", new DeviceAction(c.DeviceId)));
        Assert.Single(results, x => x.StatusCode == HttpStatusCode.OK);
        Assert.Single(results, x => x.StatusCode == HttpStatusCode.TooManyRequests);
    }

    [Fact]
    public async Task Withdrawal_blocks_new_access_until_explicit_current_acceptance_and_owner_revocation_still_applies()
    {
        using var c = await New(); await c.Activate(); await Grant(c);
        var issued = await Lease(c); Assert.Equal(HttpStatusCode.OK, issued.StatusCode);
        var original = await issued.Content.ReadFromJsonAsync<JsonElement>();
        // PostgreSQL stores microseconds; compare its exact persisted before/after
        // value, not the response's 100-nanosecond CLR clock representation.
        DateTimeOffset expiry = default; string? tokenDigest = null;
        await server.WithDb(async db => { var lease = await db.RunLeases.SingleAsync(); expiry = lease.ExpiresAt; tokenDigest = lease.TokenDigest; });
        Assert.Equal(original.GetProperty("expiresAt").GetDateTimeOffset().ToUnixTimeSeconds(), expiry.ToUnixTimeSeconds());
        Assert.Equal(HttpStatusCode.OK, (await c.Send("delete-reports", "/api/support/delete-reports", new { })).StatusCode);
        var rejected = await Lease(c); Assert.Equal(HttpStatusCode.Forbidden, rejected.StatusCode);
        Assert.Equal("profile_acceptance_required", (await rejected.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("error").GetString());
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Send("activate", "/api/devices/activate", new DeviceAction(c.DeviceId))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Send("transfer", "/api/devices/transfer", new DeviceAction(c.DeviceId))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Send("profile", "/api/support/profiles", Profile(c))).StatusCode);
        await c.Register(); // An existing identity remains usable for support/reacceptance.
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(c)).StatusCode);
        await server.WithDb(async db => { Assert.Null((await db.Accounts.SingleAsync(x => x.Id == c.AccountId)).DiagnosticsAcceptedAt); var lease = await db.RunLeases.SingleAsync(); Assert.Equal(expiry, lease.ExpiresAt); Assert.Equal(tokenDigest, lease.TokenDigest); });
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Send("accept-sharing", "/api/support/accept-sharing", new AcceptProfile("apollo-profile/1"))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(c)).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await c.Send("accept-sharing", "/api/support/accept-sharing", new AcceptProfile(ProfilePolicy.Version))).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await Lease(c)).StatusCode);
        using var owner = await New(true);
        var result = await TestServer.Form(owner.Browser, "/owner/revoke", new() { ["email"] = c.Email }, "/owner");
        Assert.Equal(HttpStatusCode.Redirect, result.StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(c)).StatusCode);
        await c.Register();
    }

    [Fact]
    public async Task Old_policy_upload_failures_and_unknown_fields_are_distinct_from_current_acceptance()
    {
        using var c = await New(); await c.Activate(); await Grant(c);
        // Successful profile delivery is not a licensing prerequisite. Unknown fields
        // and rate-limited/rejected uploads must not mutate acceptance.
        Assert.Equal(HttpStatusCode.OK, (await Lease(c)).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Send("profile", "/api/support/profiles", new { unknown = true })).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await Lease(c)).StatusCode);
        var unknown = Profile(c) with { Gpu = "unknown", GpuDriver = "unknown", RamBytes = null, TitanFirmware = "unknown" };
        Assert.Equal(HttpStatusCode.OK, (await c.Send("profile", "/api/support/profiles", unknown)).StatusCode);
        await server.WithDb(async db => { (await db.Accounts.SingleAsync(x => x.Id == c.AccountId)).DiagnosticsPolicyVersion = "apollo-profile/1"; await db.SaveChangesAsync(); });
        Assert.Equal(HttpStatusCode.Forbidden, (await Lease(c)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Send("activate", "/api/devices/activate", new DeviceAction(c.DeviceId))).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await TestServer.Form(c.Browser, "/support/sharing", new() { ["enabled"] = "true" }, "/support")).StatusCode);
        Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(c.Browser, "/support/sharing", new() { ["enabled"] = "true", ["policyVersion"] = ProfilePolicy.Version }, "/support")).StatusCode);
        Assert.Equal(HttpStatusCode.OK, (await Lease(c)).StatusCode);
    }

    [Fact]
    public async Task Diagnostics_reject_cross_device_unknown_fields_limits_and_expire()
    {
        using var c = await New();
        Assert.Equal(HttpStatusCode.Forbidden, (await c.Send("profile", "/api/support/profiles", Profile(c) with { DeviceId = Guid.NewGuid() })).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Send("profile", "/api/support/profiles", new { schemaVersion = 1, unexpected = "secret" })).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Send("profile", "/api/support/profiles", Profile(c) with { Paths = Enumerable.Repeat("x", 13).ToArray() })).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await c.Send("profile", "/api/support/profiles", Profile(c) with { Events = [new("free text password", "titan", server.Clock.Now)] })).StatusCode);
        for (var i = 0; i < 8; i++) Assert.Equal(HttpStatusCode.OK, (await c.Send("profile", "/api/support/profiles", Profile(c))).StatusCode);
        Assert.Equal(HttpStatusCode.TooManyRequests, (await c.Send("profile", "/api/support/profiles", Profile(c))).StatusCode);
        await server.WithDb(async db => { await RetentionWorker.Purge(db, server.Clock.Now.AddDays(31)); Assert.False(await db.DiagnosticReports.AnyAsync()); });
    }

    [Fact]
    public async Task Migration_roundtrip_preserves_foundation_accounts_and_reapplies()
    {
        await server.WithDb(async db =>
        {
            var migrations = db.Database.GetMigrations().ToArray(); Assert.True(migrations.Length >= 2);
            var migrator = db.GetService<IMigrator>();
            await migrator.MigrateAsync(migrations[0]);
            var id = Guid.NewGuid();
            await db.Database.ExecuteSqlInterpolatedAsync($"INSERT INTO \"Accounts\" (\"Id\", \"Email\", \"Subject\", \"Role\", \"CreatedAt\") VALUES ({id}, {"migration@example.test"}, {id.ToString()}, {0}, {DateTimeOffset.UtcNow})");
            await migrator.MigrateAsync();
            Assert.True(await db.Accounts.AnyAsync(x => x.Id == id));
            Assert.Empty(await db.Database.GetPendingMigrationsAsync());
        });
    }
}
