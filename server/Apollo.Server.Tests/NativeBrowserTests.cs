using System.Net;
using System.Diagnostics;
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

    [Fact]
    public async Task Owner_reports_are_readable_on_desktop_and_mobile_with_search_and_history()
    {
        using var owner = new Customer(server) { Email = "owner@example.test" }; await owner.Create(true);
        using var customer = new Customer(server) { Email = "player@example.test" }; await customer.Create(); await customer.Register();
        await server.WithDb(async db => {
            var device = await db.DeviceRegistrations.SingleAsync(x => x.Id == customer.DeviceId); device.DisplayName = "Gaming PC";
            device.ApolloVersion = "0.4.6"; device.VersionReportedAt = server.Clock.Now;
            db.SwingActivities.Add(new Apollo.Server.Diagnostics.SwingActivity { Id = Guid.NewGuid(), AccountId = customer.AccountId,
                DeviceId = device.Id, Total = 235, StartedAt = server.Clock.Now.AddHours(-1), UpdatedAt = server.Clock.Now });
            foreach (var age in new[] { 0, 1 }) db.DiagnosticReports.Add(new DiagnosticReport {
                AccountId = customer.AccountId, DeviceId = customer.DeviceId, CollectedAt = DateTimeOffset.Parse("2026-10-10T16:46:03Z").AddDays(-age),
                ReceivedAt = server.Clock.Now, DeleteAfter = server.Clock.Now.AddDays(10), Gpu = "Intel(R) Graphics; NVIDIA GeForce RTX 5070 Ti",
                Driver = "32.0.101.8801; 32.0.15.9186", WindowsBuild = "26200", ApolloVersion = "0.4.0", Script = "auto-swing", ObservedIp = "192.0.2.10", ProfileJson = "{}" });
            await db.SaveChangesAsync();
        });
        var origin = server.ClientOptions.BaseAddress.GetLeftPart(UriPartial.Authority);
        using var playwright = await Playwright.CreateAsync();
        await using var browser = await playwright.Chromium.LaunchAsync(new() { Headless = true });
        await using var context = await browser.NewContextAsync(new() { IgnoreHTTPSErrors = true, ServiceWorkers = ServiceWorkerPolicy.Block, ViewportSize = new() { Width = 1440, Height = 1000 } });
        await context.RouteAsync("**/*", async route => { if (new Uri(route.Request.Url).GetLeftPart(UriPartial.Authority) == origin) await route.ContinueAsync(); else await route.AbortAsync(); });
        var page = await context.NewPageAsync();
        await page.GotoAsync(origin + "/account/login");
        await page.GetByLabel("Email", new() { Exact = true }).FillAsync(owner.Email);
        await page.GetByLabel("Password", new() { Exact = true }).FillAsync(Customer.Password);
        await page.GetByRole(AriaRole.Button, new() { Name = "Sign in to website", Exact = true }).ClickAsync();
        await AssertSignedInSupportPage(page, origin, owner.Email);
        await page.GotoAsync(origin + "/owner");
        await Assertions.Expect(page.Locator(".account-confirmation")).ToHaveCountAsync(0);
        await Assertions.Expect(page.GetByRole(AriaRole.Navigation, new() { Name = "Admin navigation" }).Locator("[aria-current=page]")).ToHaveTextAsync("Overview");
        await Assertions.Expect(page.Locator(".report-card")).ToHaveCountAsync(1);
        await Assertions.Expect(page.Locator(".report-card h3")).ToHaveTextAsync(customer.Email);
        await Assertions.Expect(page.Locator(".report-collected time")).ToHaveTextAsync("Oct 10, 2026 at 12:46 PM EDT");
        await Assertions.Expect(page.Locator(".report-identifiers code").First).ToBeHiddenAsync();
        var screenshots = Environment.GetEnvironmentVariable("APOLLO_TEST_OWNER_REPORTS_SCREENSHOTS");
        if (!string.IsNullOrEmpty(screenshots)) { Directory.CreateDirectory(screenshots); await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "reports-desktop.png"), FullPage = true }); }
        await page.SetViewportSizeAsync(390, 844);
        await Assertions.Expect(page.GetByRole(AriaRole.Button, new() { Name = "Sign out", Exact = true })).ToBeVisibleAsync();
        await page.WaitForFunctionAsync("document.documentElement.scrollWidth <= window.innerWidth", null, new() { Timeout = 5000 });
        if (!string.IsNullOrEmpty(screenshots)) await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "reports-mobile.png"), FullPage = true });
        await page.GetByLabel("Show report history", new() { Exact = true }).CheckAsync();
        await page.GetByRole(AriaRole.Button, new() { Name = "Filter reports", Exact = true }).ClickAsync();
        await Assertions.Expect(page.Locator(".report-card")).ToHaveCountAsync(2);
        await page.GetByPlaceholder("Search customer email").FillAsync("no-match@example.test");
        await page.GetByRole(AriaRole.Button, new() { Name = "Filter reports", Exact = true }).ClickAsync();
        await Assertions.Expect(page.Locator(".report-card")).ToHaveCountAsync(0);
        await page.SetViewportSizeAsync(1440, 1050);
        await page.GotoAsync(origin + "/owner/users");
        await page.GetByLabel("Apollo version", new() { Exact = true }).FillAsync("0.4.6");
        await page.GetByRole(AriaRole.Button, new() { Name = "Search users", Exact = true }).ClickAsync();
        await Assertions.Expect(page.Locator("tr[data-account-id]")).ToHaveCountAsync(1);
        await Assertions.Expect(page.Locator("[data-swing-total='235']")).ToContainTextAsync("235 reported");
        await Assertions.Expect(page.Locator("tr[data-account-id]")).ToContainTextAsync(customer.Email);
        if (!string.IsNullOrEmpty(screenshots)) await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "activity-desktop.png"), FullPage = true });
        await page.SetViewportSizeAsync(390, 844);
        await page.WaitForFunctionAsync("document.documentElement.scrollWidth <= window.innerWidth", null, new() { Timeout = 5000 });
        if (!string.IsNullOrEmpty(screenshots)) await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "activity-mobile.png"), FullPage = true });
        await page.GetByRole(AriaRole.Link, new() { Name = customer.Email, Exact = true }).ClickAsync();
        await Assertions.Expect(page.Locator("[data-swing-total='235']")).ToContainTextAsync("235 reported");
        await Assertions.Expect(page.Locator("body")).ToContainTextAsync("0.4.6");
    }

    [Fact]
    public async Task Owner_model_assignments_distinguish_staged_versions_and_work_on_mobile()
    {
        using var owner = new Customer(server) { Email = "owner@example.test" }; await owner.Create(true);
        var overwatch = await ModelDeliveryTests.StageModel(server, owner, "overwatch-v1", "aim-engine", "overwatch", "Overwatch");
        var fortnite = await ModelDeliveryTests.StageModel(server, owner, "fortnite-v1", "aim-engine", "fortnite", "Fortnite");
        var mlb = await ModelDeliveryTests.StageModel(server, owner, "mlb-v1", "auto-swing", "default", "MLB The Show");
        foreach (var bundle in new[] { overwatch, mlb })
            Assert.Equal(HttpStatusCode.Redirect, (await TestServer.Form(owner.Browser, "/owner/models/select", new() { ["version"] = bundle.Id }, "/owner/models")).StatusCode);
        var origin = server.ClientOptions.BaseAddress.GetLeftPart(UriPartial.Authority);
        using var playwright = await Playwright.CreateAsync();
        await using var browser = await playwright.Chromium.LaunchAsync(new() { Headless = true });
        await using var context = await browser.NewContextAsync(new() { IgnoreHTTPSErrors = true, ServiceWorkers = ServiceWorkerPolicy.Block, ViewportSize = new() { Width = 1440, Height = 1000 } });
        await context.RouteAsync("**/*", async route => { if (new Uri(route.Request.Url).GetLeftPart(UriPartial.Authority) == origin) await route.ContinueAsync(); else await route.AbortAsync(); });
        var page = await context.NewPageAsync();
        await page.GotoAsync(origin + "/account/login");
        await page.GetByLabel("Email", new() { Exact = true }).FillAsync(owner.Email);
        await page.GetByLabel("Password", new() { Exact = true }).FillAsync(Customer.Password);
        await page.GetByRole(AriaRole.Button, new() { Name = "Sign in to website", Exact = true }).ClickAsync();
        await AssertSignedInSupportPage(page, origin, owner.Email);
        await page.GotoAsync(origin + "/owner/models");
        var card = page.Locator("[data-model-target='aim-engine/fortnite']");
        await Assertions.Expect(card.Locator(".model-assignment")).ToContainTextAsync("Not assigned yet");
        await Assertions.Expect(card.Locator("select")).ToHaveValueAsync("");
        await Assertions.Expect(page.Locator("[data-model-target='aim-engine/overwatch'] .model-assignment")).ToContainTextAsync("v1");
        await Assertions.Expect(page.GetByLabel("Encrypted registration file contents")).ToBeHiddenAsync();
        var screenshots = Environment.GetEnvironmentVariable("APOLLO_TEST_OWNER_REPORTS_SCREENSHOTS");
        if (!string.IsNullOrEmpty(screenshots)) { Directory.CreateDirectory(screenshots); await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "models-desktop.png"), FullPage = true }); }
        await page.SetViewportSizeAsync(390, 844);
        await page.WaitForFunctionAsync("document.documentElement.scrollWidth <= window.innerWidth", null, new() { Timeout = 5000 });
        if (!string.IsNullOrEmpty(screenshots)) await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "models-mobile.png"), FullPage = true });
        await card.GetByLabel("Available version").SelectOptionAsync(fortnite.Id);
        // A selection is not an assignment until the owner submits the form.
        await Assertions.Expect(card.Locator(".model-assignment")).ToContainTextAsync("Not assigned yet");
        await card.GetByRole(AriaRole.Button, new() { Name = "Assign to customers" }).ClickAsync();
        await Assertions.Expect(card.Locator(".model-assignment")).ToContainTextAsync("v1");
        using var assignments = JsonDocument.Parse(await File.ReadAllTextAsync(Path.Combine(server.Root, "model-delivery", "assignments.json")));
        Assert.Equal(fortnite.Id, assignments.RootElement.GetProperty("aim-engine/fortnite").GetString());
        Assert.Equal(overwatch.Id, assignments.RootElement.GetProperty("aim-engine/overwatch").GetString());
        await page.GetByText("Register an encrypted model", new() { Exact = true }).ClickAsync();
        await Assertions.Expect(page.GetByLabel("Encrypted registration file contents")).ToBeVisibleAsync();
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public async Task Owner_can_find_customer_reveal_copy_and_hide_keys_without_page_overflow(bool javaScript)
    {
        using var owner = new Customer(server) { Email = "owner@example.test" }; await owner.Create(true);
        using var customer = new Customer(server) { Email = "customer@example.test" }; await customer.Create();
        var issued = await TestServer.Form(owner.Browser, "/owner/keys", new() { ["product"] = "auto-swing", ["days"] = "30" });
        var usedKey = System.Text.RegularExpressions.Regex.Match(await issued.Content.ReadAsStringAsync(), "SV-(?:[A-F0-9]{5}-){7}[A-F0-9]{5}").Value;
        Assert.NotEmpty(usedKey);
        await TestServer.Form(customer.Browser, "/account/redeem", new() { ["key"] = usedKey });
        var origin = server.ClientOptions.BaseAddress.GetLeftPart(UriPartial.Authority);
        using var playwright = await Playwright.CreateAsync();
        await using var browser = await playwright.Chromium.LaunchAsync(new() { Headless = true });
        await using var context = await browser.NewContextAsync(new()
        {
            IgnoreHTTPSErrors = true, JavaScriptEnabled = javaScript, ServiceWorkers = ServiceWorkerPolicy.Block,
            ViewportSize = new() { Width = 1440, Height = 1050 }
        });
        await context.RouteAsync("**/*", async route =>
        {
            if (new Uri(route.Request.Url).GetLeftPart(UriPartial.Authority) == origin) await route.ContinueAsync();
            else await route.AbortAsync();
        });
        var page = await context.NewPageAsync();
        var cspBlocked = false;
        page.Console += (_, message) => { if (message.Text.Contains("Content Security Policy", StringComparison.OrdinalIgnoreCase)) cspBlocked = true; };
        await page.GotoAsync(origin + "/account/login");
        await page.GetByLabel("Email", new() { Exact = true }).FillAsync(owner.Email);
        await page.GetByLabel("Password", new() { Exact = true }).FillAsync(Customer.Password);
        await page.GetByRole(AriaRole.Button, new() { Name = "Sign in to website", Exact = true }).ClickAsync();
        await AssertSignedInSupportPage(page, origin, owner.Email);
        await page.GotoAsync(origin + "/owner/keys");
        await page.Locator(".key-generator summary").ClickAsync();
        await page.GetByRole(AriaRole.Button, new() { Name = "Generate one key", Exact = true }).ClickAsync();
        var newKey = await page.GetByLabel("Full key", new() { Exact = true }).InputValueAsync();
        Assert.Matches("^SV-(?:[A-F0-9]{5}-){7}[A-F0-9]{5}$", newKey);
        if (javaScript)
        {
            await context.GrantPermissionsAsync(new[] { "clipboard-read", "clipboard-write" });
            await page.GetByRole(AriaRole.Button, new() { Name = "Copy key", Exact = true }).ClickAsync();
            await Assertions.Expect(page.Locator("#key-copy-status")).ToHaveTextAsync("Key copied.");
            Assert.Equal(newKey, await page.EvaluateAsync<string>("navigator.clipboard.readText()"));
        }
        await page.GetByRole(AriaRole.Link, new() { Name = "Back to keys", Exact = true }).ClickAsync();
        await Assertions.Expect(page.GetByRole(AriaRole.Link, new() { Name = customer.Email, Exact = true })).ToBeVisibleAsync();
        Assert.DoesNotContain(newKey, await page.ContentAsync()); Assert.DoesNotContain(usedKey, await page.ContentAsync());
        var screenshots = Environment.GetEnvironmentVariable("APOLLO_TEST_OWNER_KEYS_SCREENSHOTS");
        if (javaScript && !string.IsNullOrEmpty(screenshots))
        {
            Directory.CreateDirectory(screenshots);
            await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "keys-desktop.png"), FullPage = true });
        }
        var row = page.Locator("tr[data-key-id]").Filter(new() { HasText = "Ready to redeem" });
        await row.GetByRole(AriaRole.Link).ClickAsync();
        var detailsUrl = page.Url;
        Assert.DoesNotContain(newKey, await page.ContentAsync());
        await page.GetByRole(AriaRole.Button, new() { Name = "Reveal key", Exact = true }).ClickAsync();
        await Assertions.Expect(page.GetByLabel("Full key", new() { Exact = true })).ToHaveValueAsync(newKey);
        await page.GetByRole(AriaRole.Link, new() { Name = "Hide key", Exact = true }).ClickAsync();
        await Assertions.Expect(page).ToHaveURLAsync(detailsUrl);
        Assert.DoesNotContain(newKey, await page.ContentAsync());
        if (javaScript)
        {
            await page.SetViewportSizeAsync(390, 844);
            await page.WaitForFunctionAsync("document.documentElement.scrollWidth <= window.innerWidth", null, new() { Timeout = 5000 });
            if (!string.IsNullOrEmpty(screenshots)) await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "key-details-mobile.png"), FullPage = true });
            await page.GetByRole(AriaRole.Link, new() { Name = "All license keys", Exact = false }).ClickAsync();
            // Navigation can commit before the stylesheet arrives. Assert the
            // final visible layout, allowing it to settle without a fixed sleep.
            await Assertions.Expect(page.GetByRole(AriaRole.Region, new() { Name = "License keys", Exact = true }))
                .ToHaveCSSAsync("overflow-x", "auto");
            await page.WaitForFunctionAsync("document.documentElement.scrollWidth <= window.innerWidth", null, new() { Timeout = 5000 });
            if (!string.IsNullOrEmpty(screenshots)) await page.ScreenshotAsync(new() { Path = Path.Combine(screenshots, "keys-mobile.png"), FullPage = true });
        }
        Assert.False(cspBlocked);
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public async Task Registration_confirmations_and_password_visibility_work_in_the_browser(bool javaScript)
    {
        using var initialize = server.Browser(); // Starts the isolated HTTPS server.
        var origin = server.ClientOptions.BaseAddress.GetLeftPart(UriPartial.Authority);
        using var playwright = await Playwright.CreateAsync();
        await using var browser = await playwright.Chromium.LaunchAsync(new() { Headless = true });
        await using var context = await browser.NewContextAsync(new()
        {
            IgnoreHTTPSErrors = true, JavaScriptEnabled = javaScript, ServiceWorkers = ServiceWorkerPolicy.Block,
            ViewportSize = new() { Width = 390, Height = 844 }
        });
        await context.RouteAsync("**/*", async route =>
        {
            if (new Uri(route.Request.Url).GetLeftPart(UriPartial.Authority) == origin) await route.ContinueAsync();
            else await route.AbortAsync();
        });
        var page = await context.NewPageAsync();
        var cspBlocked = false;
        page.Console += (_, message) => { if (message.Text.Contains("Content Security Policy", StringComparison.OrdinalIgnoreCase)) cspBlocked = true; };
        var response = await page.GotoAsync(origin + "/account/register");
        Assert.Contains("form-action 'self'", (await response!.AllHeadersAsync())["content-security-policy"]);
        async Task Fill(string confirmEmail, string confirmPassword)
        {
            await page.GetByLabel("Email", new() { Exact = true }).FillAsync("forms@example.test");
            await page.GetByLabel("Confirm email", new() { Exact = true }).FillAsync(confirmEmail);
            await page.GetByLabel("Password", new() { Exact = true }).FillAsync(Customer.Password);
            await page.GetByLabel("Confirm password", new() { Exact = true }).FillAsync(confirmPassword);
            await page.Locator("input[name=acceptDiagnostics]").CheckAsync();
        }
        await Fill("typo@example.test", "Wrong-confirmation-123!");
        if (javaScript)
        {
            foreach (var field in new[] { ("Password", "password"), ("Confirm password", "confirmed password") })
            {
                var input = page.GetByLabel(field.Item1, new() { Exact = true });
                var toggle = page.GetByRole(AriaRole.Button, new() { Name = "Show " + field.Item2, Exact = true });
                var before = await input.InputValueAsync();
                await toggle.ClickAsync();
                Assert.Equal("text", await input.GetAttributeAsync("type"));
                var hide = page.GetByRole(AriaRole.Button, new() { Name = "Hide " + field.Item2, Exact = true });
                Assert.Equal("true", await hide.GetAttributeAsync("aria-pressed"));
                Assert.Equal(before, await input.InputValueAsync());
                await hide.ClickAsync();
                Assert.Equal("password", await input.GetAttributeAsync("type"));
            }
            Assert.Equal("Email addresses must match.", await page.Locator("input[name=confirmEmail]").EvaluateAsync<string>("element => element.validationMessage"));
            Assert.Equal("Passwords must match.", await page.Locator("input[name=confirmPassword]").EvaluateAsync<string>("element => element.validationMessage"));
            Assert.True(await page.EvaluateAsync<bool>("document.documentElement.scrollWidth <= window.innerWidth"));
            var screenshot = Environment.GetEnvironmentVariable("APOLLO_TEST_FORM_SCREENSHOT");
            if (!string.IsNullOrEmpty(screenshot)) await page.ScreenshotAsync(new() { Path = screenshot, FullPage = true });
        }
        else Assert.False(await page.Locator("button[data-password-toggle]").First.IsVisibleAsync());
        await page.GetByRole(AriaRole.Button, new() { Name = "Create account", Exact = true }).ClickAsync();
        if (!javaScript) Assert.Contains("Email addresses must match", await page.ContentAsync());
        await server.WithDb(async db => Assert.False(await db.Users.AnyAsync()));
        await Fill("forms@example.test", "Wrong-confirmation-123!");
        await page.GetByRole(AriaRole.Button, new() { Name = "Create account", Exact = true }).ClickAsync();
        if (!javaScript) Assert.Contains("Passwords must match", await page.ContentAsync());
        await server.WithDb(async db => Assert.False(await db.Users.AnyAsync()));
        await Fill("FORMS@example.test", Customer.Password);
        await page.GetByRole(AriaRole.Button, new() { Name = "Create account", Exact = true }).ClickAsync();
        await AssertSignedInSupportPage(page, origin, "forms@example.test");
        await server.WithDb(async db => Assert.Equal("forms@example.test", (await db.Users.SingleAsync()).Email));
        Assert.False(cspBlocked);
        await page.GetByRole(AriaRole.Status, new() { Name = "Signed-in account" })
            .GetByRole(AriaRole.Button, new() { Name = "Sign out", Exact = true }).ClickAsync();
        await Assertions.Expect(page).ToHaveURLAsync(origin + "/account/login");
        if (javaScript)
        {
            await page.GetByLabel("Password", new() { Exact = true }).FillAsync(Customer.Password);
            await page.GetByRole(AriaRole.Button, new() { Name = "Show password", Exact = true }).ClickAsync();
            Assert.Equal("text", await page.Locator("input[name=password]").GetAttributeAsync("type"));
            await page.GetByRole(AriaRole.Button, new() { Name = "Hide password", Exact = true }).ClickAsync();
            Assert.Equal("password", await page.Locator("input[name=password]").GetAttributeAsync("type"));
        }
    }

    [Fact]
    public async Task Website_sign_in_is_ready_when_account_is_visible_even_if_a_resource_is_pending()
    {
        using var customer = new Customer(server); await customer.Create();
        var origin = server.ClientOptions.BaseAddress.GetLeftPart(UriPartial.Authority);
        using var playwright = await Playwright.CreateAsync();
        await using var browser = await playwright.Chromium.LaunchAsync(new() { Headless = true });
        await using var context = await browser.NewContextAsync(new() { IgnoreHTTPSErrors = true, ServiceWorkers = ServiceWorkerPolicy.Block });
        var resourceRequested = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var releaseResource = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        await context.RouteAsync("**/*", async route =>
        {
            var url = new Uri(route.Request.Url);
            if (url.GetLeftPart(UriPartial.Authority) != origin) { await route.AbortAsync(); return; }
            if (url.AbsolutePath == "/test-pending-image.svg")
            {
                resourceRequested.TrySetResult();
                await releaseResource.Task;
                await route.FulfillAsync(new() { ContentType = "image/svg+xml", Body = "<svg xmlns='http://www.w3.org/2000/svg'/>" });
            }
            else if (url.AbsolutePath == "/support")
            {
                // Keep a same-origin image pending after the real authenticated
                // page renders, so page-load completion cannot stand in for login.
                var response = await route.FetchAsync();
                var body = (await response.TextAsync()).Replace("</body>", "<img hidden src='/test-pending-image.svg'></body>", StringComparison.Ordinal);
                await route.FulfillAsync(new() { Response = response, Body = body });
            }
            else await route.ContinueAsync();
        });
        var page = await context.NewPageAsync();
        try
        {
            await page.GotoAsync(origin + "/account/login");
            await page.Locator("input[name=email]").FillAsync(customer.Email);
            await page.Locator("input[name=password]").FillAsync(Customer.Password);
            await page.GetByRole(AriaRole.Button, new() { Name = "Sign in to website", Exact = true }).ClickAsync();
            await Assertions.Expect(page.GetByRole(AriaRole.Heading, new() { Name = "Your support tickets", Exact = true })).ToBeVisibleAsync();
            // Redirected requests are not intercepted by Playwright routing;
            // reload the authenticated page to apply the pending-resource fixture.
            await page.GotoAsync(origin + "/support", new() { WaitUntil = WaitUntilState.DOMContentLoaded });
            await resourceRequested.Task.WaitAsync(TimeSpan.FromSeconds(5));
            await AssertSignedInSupportPage(page, origin, customer.Email);
            Assert.NotEqual("complete", await page.EvaluateAsync<string>("document.readyState"));
        }
        finally { releaseResource.TrySetResult(); }
        await page.WaitForLoadStateAsync(LoadState.Load);
    }

    [QtNativeFact]
    public async Task Actual_Qt_client_exchanges_code_and_registers_Cng_device()
    {
        var executable = Environment.GetEnvironmentVariable("APOLLO_TEST_NATIVE_CLIENT");
        Assert.True(!string.IsNullOrEmpty(executable) && File.Exists(executable), "Build and select the native_signin_fixture test executable.");
        using var customer = new Customer(server); await customer.Create();
        var origin = server.ClientOptions.BaseAddress.GetLeftPart(UriPartial.Authority);
        using var certificate = X509CertificateLoader.LoadPkcs12FromFile(Path.Combine(server.Root, "browser-tls.pfx"), null);
        using var process = new Process { StartInfo = new ProcessStartInfo(executable!) {
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardInput = true,
            RedirectStandardOutput = true, RedirectStandardError = true
        }};
        Assert.True(process.Start());
        var errors = process.StandardError.ReadToEndAsync(); // Never publish raw library network diagnostics.
        try
        {
            await process.StandardInput.WriteLineAsync(JsonSerializer.Serialize(new { origin = origin + "/", certificate = certificate.ExportCertificatePem() }));
            process.StandardInput.Close();
            var first = await process.StandardOutput.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(10));
            Assert.False(string.IsNullOrEmpty(first), "Qt did not initialize its isolated device key and callback.");
            var authorize = JsonDocument.Parse(first!).RootElement.GetProperty("authorize").GetString()!;
            var authorization = new Uri(authorize);
            Assert.True(authorization.GetLeftPart(UriPartial.Authority) == origin, "Qt authorization must remain on the disposable origin.");
            var query = QueryHelpers.ParseQuery(authorization.Query);
            var callback = new Uri(query["redirect_uri"].ToString());
            Assert.True(callback.Scheme == "http" && callback.Host == "127.0.0.1" && callback.Port > 1024 && callback.AbsolutePath == "/callback");
            Assert.Equal("S256", query["code_challenge_method"].ToString());
            Assert.False(string.IsNullOrEmpty(query["state"]));
            using (var scope = server.Services.CreateScope())
            {
                var manager = scope.ServiceProvider.GetRequiredService<IOpenIddictApplicationManager>();
                var application = (await manager.FindByClientIdAsync("apollo-desktop"))!;
                var descriptor = new OpenIddictApplicationDescriptor();
                await manager.PopulateAsync(descriptor, application);
                descriptor.RedirectUris.Clear(); descriptor.RedirectUris.Add(callback);
                await manager.UpdateAsync(application, descriptor);
            }
            using var playwright = await Playwright.CreateAsync();
            await using var browser = await playwright.Chromium.LaunchAsync(new() { Headless = true });
            await using var context = await browser.NewContextAsync(new() { ServiceWorkers = ServiceWorkerPolicy.Block, IgnoreHTTPSErrors = true });
            await context.RouteAsync("**/*", async route => {
                var uri = new Uri(route.Request.Url);
                if (uri.GetLeftPart(UriPartial.Authority) == origin || uri.GetLeftPart(UriPartial.Path) == callback.GetLeftPart(UriPartial.Path)) await route.ContinueAsync();
                else await route.AbortAsync();
            });
            var page = await context.NewPageAsync();
            try
            {
                await page.GotoAsync(authorize);
                await page.Locator("input[name=email]").FillAsync(customer.Email);
                await page.Locator("input[name=password]").FillAsync(Customer.Password);
                await page.GetByRole(AriaRole.Button, new() { Name = "Sign in and connect Apollo", Exact = true }).ClickAsync();
            }
            catch (PlaywrightException) { throw new Xunit.Sdk.XunitException("Native fixture browser submission failed; URLs and form data withheld."); }
            var observations = new List<(string Path, int Http, int Error)>();
            JsonElement? result = null;
            while (await process.StandardOutput.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(45)) is { } line)
            {
                var value = JsonDocument.Parse(line).RootElement;
                if (value.TryGetProperty("path", out var path)) observations.Add((path.GetString()!, value.GetProperty("http").GetInt32(), value.GetProperty("networkError").GetInt32()));
                if (value.TryGetProperty("signedIn", out _)) result = value.Clone();
            }
            await process.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(5));
            var stages = string.Join(", ", observations.Select(o => $"{o.Path}:{o.Http}/network-{o.Error}"));
            Assert.True(process.ExitCode == 0 && result?.GetProperty("signedIn").GetBoolean() == true, "Actual Qt sign-in failed. Safe request stages: " + stages);
            foreach (var path in new[] { "/connect/token", "/api/devices/challenge", "/api/devices/register", "/api/account" })
                Assert.Contains(observations, o => o.Path == path && o.Http == 200 && o.Error == 0);
            Assert.Equal(customer.Email, result!.Value.GetProperty("email").GetString());
            Assert.False(result.Value.GetProperty("executionAllowed").GetBoolean());
            var statuses = server.Services.GetRequiredService<Apollo.Server.Diagnostics.NativeSignInChecks>().Snapshot();
            foreach (var stage in new[] { "token", "challenge", "registration", "account" })
                Assert.Contains(statuses, s => s.Stage == stage && s.Status == 200);
            Assert.Single(statuses.Select(s => s.Reference).Distinct());
            var deviceKey = result.Value.GetProperty("deviceId").GetString();
            Assert.True(deviceKey == query["device_key"].ToString());
            await server.WithDb(async db => {
                var device = await db.DeviceRegistrations.SingleAsync();
                Assert.Equal(customer.AccountId, device.AccountId);
                Assert.Equal(deviceKey, device.KeyThumbprint);
                Assert.Empty(await db.DiagnosticReports.ToListAsync());
            });
        }
        finally
        {
            if (!process.HasExited) process.Kill(entireProcessTree: true);
            await process.WaitForExitAsync(); _ = await errors;
        }
    }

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
            try
            {
                await AssertSignedInSupportPage(page, origin, c.Email);
            }
            catch (Exception error) when (error is TimeoutException or PlaywrightException)
            {
                Assert.Fail($"Website sign-in setup failed before the native {flow} flow. Expected /support with signed-in account status; observed path {new Uri(page.Url).AbsolutePath}. {error.Message}");
            }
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
        if (register)
        {
            await page.Locator("input[name=confirmEmail]").FillAsync(c.Email);
            await page.Locator("input[name=confirmPassword]").FillAsync(Customer.Password);
            await page.Locator("input[name=acceptDiagnostics]").CheckAsync();
        }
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

    private static async Task AssertSignedInSupportPage(IPage page, string origin, string email)
    {
        // WaitForURLAsync also waits for navigation lifecycle events (even with
        // Commit in our pinned .NET client). Assert observable authenticated UI
        // so an unrelated resource or late load event cannot stall native setup.
        await Assertions.Expect(page).ToHaveURLAsync(origin + "/support");
        await Assertions.Expect(page.GetByRole(AriaRole.Heading, new() { Name = "Your support tickets", Exact = true })).ToBeVisibleAsync();
        var account = page.GetByRole(AriaRole.Status, new() { Name = "Signed-in account", Exact = true });
        await Assertions.Expect(account).ToBeVisibleAsync();
        await Assertions.Expect(account).ToContainTextAsync(email);
    }

    private sealed class BrowserServer : TestServer
    {
        public BrowserServer()
        {
            Directory.CreateDirectory(Root);
            using var key = RSA.Create(2048);
            var request = new CertificateRequest("CN=localhost", key, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1);
            var names = new SubjectAlternativeNameBuilder(); names.AddDnsName("localhost"); names.AddIpAddress(IPAddress.Loopback);
            request.CertificateExtensions.Add(names.Build());
            request.CertificateExtensions.Add(new X509BasicConstraintsExtension(true, false, 0, true));
            request.CertificateExtensions.Add(new X509KeyUsageExtension(X509KeyUsageFlags.DigitalSignature | X509KeyUsageFlags.KeyCertSign, true));
            using var cert = request.CreateSelfSigned(DateTimeOffset.UtcNow.AddDays(-1), DateTimeOffset.UtcNow.AddDays(1));
            File.WriteAllBytes(Path.Combine(Root, "browser-tls.pfx"), cert.Export(X509ContentType.Pfx));
            UseKestrel(options => {
                options.Configure(new ConfigurationBuilder().Build());
                options.Listen(IPAddress.Loopback, 0, listener => listener.UseHttps(Path.Combine(Root, "browser-tls.pfx")));
            });
        }
        public override HttpClient Browser()
        {
            using var certificate = X509CertificateLoader.LoadPkcs12FromFile(Path.Combine(Root, "browser-tls.pfx"), null);
            var expected = certificate.GetCertHashString(HashAlgorithmName.SHA256);
            return new HttpClient(new HttpClientHandler
            {
                AllowAutoRedirect = false,
                ServerCertificateCustomValidationCallback = (_, cert, _, _) => cert?.GetCertHashString(HashAlgorithmName.SHA256) == expected
            }) { BaseAddress = ClientOptions.BaseAddress };
        }
    }
}

public sealed class QtNativeFactAttribute : FactAttribute
{
    public QtNativeFactAttribute()
    {
        if (!OperatingSystem.IsWindows()) Skip = "Actual Windows CNG/Qt integration runs in the Windows job.";
        else if (string.IsNullOrEmpty(Environment.GetEnvironmentVariable("APOLLO_TEST_NATIVE_CLIENT")))
            Skip = "Requires built native_signin_fixture and APOLLO_TEST_NATIVE_CLIENT; not verified by a backend-only run.";
    }
}
