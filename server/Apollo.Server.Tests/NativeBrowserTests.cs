using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using System.Text.Json;
using Apollo.Server.Security;
using Apollo.Server.Data;
using Microsoft.AspNetCore.Identity;
using Microsoft.EntityFrameworkCore;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Hosting.Server;
using Microsoft.AspNetCore.Hosting.Server.Features;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.WebUtilities;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.Logging;
using Microsoft.Playwright;
using OpenIddict.Abstractions;
using Xunit;

namespace Apollo.Server.Tests;

// Chromium enforces CSP on the real ASP.NET-rendered forms and redirect chain.
// Both Kestrel and the inert callback listen on fresh loopback ports, not 7443
// or 52891. The browser uses a fresh temporary profile and synthetic credentials.
public sealed class NativeBrowserTests : IAsyncLifetime
{
    private readonly BrowserServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();

    [Theory]
    [InlineData("login")]
    [InlineData("register")]
    [InlineData("policy")]
    [InlineData("mfa")]
    [InlineData("no-javascript")]
    public async Task Chromium_form_submission_reaches_native_callback_and_exchanges_real_code(string flow)
    {
        var register = flow == "register";
        using var c = new Customer(server);
        if (!register) await c.Create();
        string? authenticator = null;
        if (flow == "policy")
            await server.WithDb(async db => { (await db.Accounts.SingleAsync()).DiagnosticsAcceptedAt = null; await db.SaveChangesAsync(); });
        if (flow == "mfa")
        {
            using var scope = server.Services.CreateScope();
            var users = scope.ServiceProvider.GetRequiredService<UserManager<AuthUser>>();
            var user = (await users.FindByEmailAsync(c.Email))!;
            Assert.True((await users.ResetAuthenticatorKeyAsync(user)).Succeeded);
            authenticator = await users.GetAuthenticatorKeyAsync(user);
            Assert.True((await users.SetTwoFactorEnabledAsync(user, true)).Succeeded);
        }
        var callback = new TaskCompletionSource<Uri>(TaskCreationOptions.RunContinuationsAsynchronously);
        var callbackBuilder = WebApplication.CreateBuilder();
        callbackBuilder.Configuration.Sources.Clear();
        callbackBuilder.Logging.ClearProviders();
        callbackBuilder.WebHost.ConfigureKestrel(options => options.Listen(IPAddress.Loopback, 0));
        await using var callbackHost = callbackBuilder.Build();
        callbackHost.MapGet("/callback", (HttpContext http) =>
        {
            Assert.Equal(0, http.Request.ContentLength ?? 0);
            callback.TrySetResult(new Uri("http://" + http.Request.Host + http.Request.Path + http.Request.QueryString));
            return Results.Content("<h1>Return to Apollo</h1>", "text/html");
        });
        await callbackHost.StartAsync();
        var callbackUrl = callbackHost.Services.GetRequiredService<IServer>().Features.Get<IServerAddressesFeature>()!.Addresses.Single() + "/callback";
        // Change only this isolated database's registered redirect URI. Never
        // send synthetic codes to a real, possibly running Apollo listener.
        using (var scope = server.Services.CreateScope())
        {
            var manager = scope.ServiceProvider.GetRequiredService<IOpenIddictApplicationManager>();
            var application = (await manager.FindByClientIdAsync("apollo-desktop"))!;
            var descriptor = new OpenIddictApplicationDescriptor();
            await manager.PopulateAsync(descriptor, application);
            descriptor.RedirectUris.Clear(); descriptor.RedirectUris.Add(new Uri(callbackUrl));
            await manager.UpdateAsync(application, descriptor);
        }
        var origin = server.ClientOptions.BaseAddress.GetLeftPart(UriPartial.Authority);
        using var playwright = await Playwright.CreateAsync();
        await using var browser = await playwright.Chromium.LaunchAsync(new() { Headless = true });
        // Trust only within this disposable browser context; no OS/customer TLS
        // setting is changed. CSP and all other browser enforcement remain on.
        await using var context = await browser.NewContextAsync(new() { ServiceWorkers = ServiceWorkerPolicy.Block, IgnoreHTTPSErrors = true, JavaScriptEnabled = flow != "no-javascript" });
        await context.RouteAsync("**/*", async route =>
        {
            var url = new Uri(route.Request.Url);
            if (url.GetLeftPart(UriPartial.Authority) == origin || url.GetLeftPart(UriPartial.Path) == callbackUrl)
                await route.ContinueAsync();
            else await route.AbortAsync();
        });
        var page = await context.NewPageAsync();
        var formActionBlocked = false;
        page.Console += (_, message) => { if (message.Text.Contains("form-action", StringComparison.Ordinal)) formActionBlocked = true; };
        if (!register && flow != "mfa")
        {
            await page.GotoAsync(origin + "/account/login");
            await page.Locator("input[name=email]").FillAsync(c.Email);
            await page.Locator("input[name=password]").FillAsync(Customer.Password);
            await page.GetByRole(AriaRole.Button, new() { Name = "Sign in to website", Exact = true }).ClickAsync();
            await page.WaitForURLAsync(origin + "/support");
        }
        var verifier = WebEncoders.Base64UrlEncode(RandomNumberGenerator.GetBytes(32));
        var state = WebEncoders.Base64UrlEncode(RandomNumberGenerator.GetBytes(32));
        var authorize = QueryHelpers.AddQueryString(origin + "/connect/authorize", new Dictionary<string, string?>
        {
            ["client_id"] = "apollo-desktop", ["response_type"] = "code", ["scope"] = "openid apollo offline_access",
            ["state"] = state, ["redirect_uri"] = callbackUrl, ["prompt"] = "login",
            ["code_challenge_method"] = "S256", ["code_challenge"] = WebEncoders.Base64UrlEncode(SHA256.HashData(Encoding.ASCII.GetBytes(verifier))),
            ["device_key"] = DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo())
        });
        await page.GotoAsync(authorize);
        if (register) await page.GetByRole(AriaRole.Link, new() { Name = "Create an account", Exact = true }).ClickAsync();
        await page.Locator("input[name=email]").FillAsync(c.Email);
        await page.Locator("input[name=password]").FillAsync(Customer.Password);
        if (register) await page.Locator("input[name=acceptDiagnostics]").CheckAsync();
        await page.GetByRole(AriaRole.Button, new() { Name = register ? "Create account" : "Sign in and connect Apollo", Exact = true }).ClickAsync();
        if (flow == "mfa")
        {
            await page.Locator("input[name=code]").FillAsync(AccountSecurityTests.Totp(authenticator!));
            await page.GetByRole(AriaRole.Button, new() { Name = "Verify", Exact = true }).ClickAsync();
        }
        if (flow == "policy")
        {
            await page.Locator("input[name=acceptDiagnostics]").CheckAsync();
            await page.GetByRole(AriaRole.Button, new() { Name = "Accept and continue", Exact = true }).ClickAsync();
        }
        if (flow == "no-javascript")
        {
            Assert.False(callback.Task.IsCompleted);
            await page.GetByRole(AriaRole.Link, new() { Name = "Continue to Apollo", Exact = true }).ClickAsync();
        }
        await Task.WhenAny(callback.Task, Task.Delay(TimeSpan.FromSeconds(8)));
        Assert.True(callback.Task.IsCompletedSuccessfully,
            formActionBlocked
                ? "Chromium blocked the native redirect with form-action CSP."
                : "The real browser never reached the native callback.");
        var returned = await callback.Task;
        Assert.False(formActionBlocked, "The corrected flow must not relax or violate form-action CSP.");
        var query = QueryHelpers.ParseQuery(returned.Query);
        Assert.Equal(state, query["state"].ToString());
        Assert.False(query.ContainsKey("error"));
        var tokens = await c.Api.PostAsync("/connect/token", new FormUrlEncodedContent(new Dictionary<string, string>
        {
            ["client_id"] = "apollo-desktop", ["grant_type"] = "authorization_code", ["code"] = query["code"].ToString(),
            ["code_verifier"] = verifier, ["redirect_uri"] = callbackUrl
        }));
        Assert.Equal(HttpStatusCode.OK, tokens.StatusCode);
        c.Token = (await tokens.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("access_token").GetString()!;
        c.Api.DefaultRequestHeaders.Authorization = new("Bearer", c.Token);
        await c.Register();
        var account = await c.Api.GetFromJsonAsync<JsonElement>("/api/account");
        Assert.Equal(c.Email, account.GetProperty("email").GetString());
        Assert.Equal(DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo()), account.GetProperty("deviceId").GetString());
    }

    private sealed class BrowserServer : TestServer
    {
        public BrowserServer() => UseKestrel(options =>
        {
            options.Configure(new ConfigurationBuilder().Build());
            options.Listen(IPAddress.Loopback, 0, listener => listener.UseHttps(Path.Combine(Root, "sign.pfx")));
        });
        public override HttpClient Browser()
        {
            using var certificate = X509CertificateLoader.LoadPkcs12FromFile(Path.Combine(Root, "sign.pfx"), null);
            var expected = certificate.GetCertHashString(HashAlgorithmName.SHA256);
            return new HttpClient(new HttpClientHandler
            {
                AllowAutoRedirect = false,
                ServerCertificateCustomValidationCallback = (_, cert, _, _) => cert?.GetCertHashString(HashAlgorithmName.SHA256) == expected
            }) { BaseAddress = ClientOptions.BaseAddress };
        }
    }
}
