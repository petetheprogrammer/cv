using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text.Json;
using System.Text.RegularExpressions;
using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Mvc.Testing;
using Microsoft.AspNetCore.TestHost;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.DependencyInjection.Extensions;
using Microsoft.Extensions.Hosting;
using Npgsql;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class TestClock : TimeProvider
{
    public DateTimeOffset Now = DateTimeOffset.UtcNow;
    public override DateTimeOffset GetUtcNow() => Now;
}

public class TestServer : WebApplicationFactory<Program>, IAsyncLifetime
{
    private readonly string database = "apollo_test_" + Guid.NewGuid().ToString("N");
    public readonly string Root = Path.Combine(Path.GetTempPath(), "apollo-webtest-" + Guid.NewGuid().ToString("N"));
    public readonly TestClock Clock = new();
    public string Connection = "";
    public Dictionary<string, string?> Settings { get; } = new();
    private string admin = "";
    protected override void ConfigureWebHost(IWebHostBuilder builder)
    {
        builder.UseEnvironment("Testing");
        builder.ConfigureTestServices(services => services.Replace(ServiceDescriptor.Singleton<TimeProvider>(Clock)));
        builder.ConfigureTestServices(services =>
        {
            // No test is allowed to send real account email, even if configured.
            foreach (var worker in services.Where(s => s.ServiceType == typeof(IHostedService) && s.ImplementationType == typeof(AccountMailWorker)).ToArray()) services.Remove(worker);
        });
    }
    protected override IHost CreateHost(IHostBuilder builder)
    {
        builder.ConfigureHostConfiguration(config => config.AddInMemoryCollection(new Dictionary<string, string?>
        {
            ["ConnectionStrings:Apollo"] = Connection,
            ["Storage:ArtifactRoot"] = Root,
            ["Security:Issuer"] = "https://localhost/",
            ["Security:SigningCertificatePath"] = Path.Combine(Root, "sign.pfx"),
            ["Security:EncryptionCertificatePath"] = Path.Combine(Root, "encrypt.pfx"),
            ["Security:LeaseKeyPath"] = Path.Combine(Root, "lease.pem"),
            ["Security:TransferCooldownSeconds"] = "0",
            ["Logging:LogLevel:Default"] = "Error"
        }.Concat(Settings)));
        return base.CreateHost(builder);
    }

    public async Task InitializeAsync()
    {
        if (!string.IsNullOrEmpty(Environment.GetEnvironmentVariable("APOLLO_SERVER_CONFIG")) || !string.IsNullOrEmpty(Environment.GetEnvironmentVariable("ConnectionStrings__Apollo")))
            throw new InvalidOperationException("Remove application/production configuration from the test process environment before running tests.");
        if (Environment.GetEnvironmentVariable("APOLLO_TEST_DATABASE_IS_DISPOSABLE") != "true") throw new InvalidOperationException("Tests require an explicitly disposable database. Use Test-Backend.ps1.");
        admin = Environment.GetEnvironmentVariable("APOLLO_TEST_PG_CONNECTION") ?? throw new InvalidOperationException("No disposable database configured.");
        var cs = new NpgsqlConnectionStringBuilder(admin);
        if (cs.Database != "postgres" || cs.Host is not ("127.0.0.1" or "localhost")) throw new InvalidOperationException("Only localhost disposable PostgreSQL clusters are accepted.");
        await using (var connection = new NpgsqlConnection(admin))
        {
            await connection.OpenAsync();
            await using var command = new NpgsqlCommand($"CREATE DATABASE {database}", connection);
            await command.ExecuteNonQueryAsync();
        }
        cs.Database = database; Connection = cs.ConnectionString;
        Directory.CreateDirectory(Root);
        foreach (var name in new[] { "sign", "encrypt" })
        {
            using var rsa = RSA.Create(2048);
            var request = new CertificateRequest("CN=Apollo tests " + name, rsa, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1);
            request.CertificateExtensions.Add(new X509KeyUsageExtension(name == "encrypt" ? X509KeyUsageFlags.KeyEncipherment : X509KeyUsageFlags.DigitalSignature, false));
            using var certificate = request.CreateSelfSigned(DateTimeOffset.UtcNow.AddDays(-1), DateTimeOffset.UtcNow.AddDays(2));
            File.WriteAllBytes(Path.Combine(Root, name + ".pfx"), certificate.Export(X509ContentType.Pfx));
        }
        using (var key = ECDsa.Create(ECCurve.NamedCurves.nistP256)) File.WriteAllText(Path.Combine(Root, "lease.pem"), key.ExportECPrivateKeyPem());
        await AuthenticationSetup.InitializeAsync(Services, new ConfigurationBuilder().Build());
    }

    async Task IAsyncLifetime.DisposeAsync()
    {
        await base.DisposeAsync();
        NpgsqlConnection.ClearAllPools();
        await using var connection = new NpgsqlConnection(admin);
        await connection.OpenAsync();
        await using var command = new NpgsqlCommand($"DROP DATABASE {database} WITH (FORCE)", connection);
        await command.ExecuteNonQueryAsync();
        Directory.Delete(Root, true);
    }

    public virtual HttpClient Browser() => CreateClient(new WebApplicationFactoryClientOptions { BaseAddress = new Uri("https://localhost"), AllowAutoRedirect = false, HandleCookies = true });
    public async Task WithDb(Func<ApolloDbContext, Task> action)
    {
        using var scope = Services.CreateScope();
        await action(scope.ServiceProvider.GetRequiredService<ApolloDbContext>());
    }
    public static async Task<HttpResponseMessage> Form(HttpClient client, string url, Dictionary<string, string> fields, string? tokenPage = null)
    {
        var html = await client.GetStringAsync(tokenPage ?? url);
        var match = Regex.Match(html, "name=\"__RequestVerificationToken\"[^>]*value=\"([^\"]+)\"");
        Assert.True(match.Success, "Expected antiforgery token on " + (tokenPage ?? url));
        fields["__RequestVerificationToken"] = WebUtility.HtmlDecode(match.Groups[1].Value);
        return await client.PostAsync(url, new FormUrlEncodedContent(fields));
    }
    public static async Task<string> NativeContinuation(HttpResponseMessage response)
    {
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        Assert.Null(response.Headers.Location);
        Assert.Contains("form-action 'self';", string.Join(";", response.Headers.GetValues("Content-Security-Policy")));
        var html = await response.Content.ReadAsStringAsync();
        var match = Regex.Match(html, "id=\"nativeSignInContinue\" href=\"([^\"]+)\"");
        Assert.True(match.Success, "Expected a local continuation link after the form POST.");
        Assert.Contains("src=\"/native-signin.js\"", html);
        Assert.DoesNotContain("<form", html);
        var destination = WebUtility.HtmlDecode(match.Groups[1].Value);
        Assert.StartsWith("/connect/authorize?", destination);
        return destination;
    }
}

public sealed class Customer : IDisposable
{
    public readonly ECDsa Key = ECDsa.Create(ECCurve.NamedCurves.nistP256);
    public readonly HttpClient Browser;
    public readonly HttpClient Api;
    public string Email = Guid.NewGuid().ToString("N") + "@example.test";
    public const string Password = "Apollo-test-only-Password-123!";
    public string Token = "";
    public string RefreshToken = "";
    public string? SessionProfile;
    public string? SessionDays;
    public Guid DeviceId;
    public Guid AccountId;
    private readonly TestServer server;
    public Customer(TestServer server) { this.server = server; Browser = server.Browser(); Api = server.Browser(); }
    public async Task Create(bool owner = false)
    {
        var response = await TestServer.Form(Browser, "/account/register", new() { ["email"] = Email, ["confirmEmail"] = Email, ["password"] = Password, ["confirmPassword"] = Password, ["acceptDiagnostics"] = "true", ["policyVersion"] = Apollo.Server.Diagnostics.ProfilePolicy.Version });
        Assert.Equal(HttpStatusCode.Redirect, response.StatusCode);
        if (owner) await server.WithDb(async db => { var a = await db.Accounts.SingleAsync(x => x.Email == Email); a.Role = AccountRole.Owner; await db.SaveChangesAsync(); });
        await Login();
    }
    public async Task Login()
    {
        var response = await TestServer.Form(Browser, "/account/login", new() { ["email"] = Email, ["password"] = Password });
        Assert.Equal(HttpStatusCode.Redirect, response.StatusCode);
        var verifier = Microsoft.IdentityModel.Tokens.Base64UrlEncoder.Encode(RandomNumberGenerator.GetBytes(32));
        var code = await Authorize(verifier);
        var exchange = new Dictionary<string, string>
        { ["client_id"] = "apollo-desktop", ["grant_type"] = "authorization_code", ["code"] = code, ["code_verifier"] = verifier, ["redirect_uri"] = "http://127.0.0.1:52891/callback" };
        if (SessionProfile is not null) { exchange[NativeSessionPolicy.ProfileParameter] = SessionProfile; exchange["device_key"] = DeviceProof.KeyId(Key.ExportSubjectPublicKeyInfo()); }
        if (SessionDays is not null) exchange[NativeSessionPolicy.LifetimeParameter] = SessionDays;
        var tokens = await Api.PostAsync("/connect/token", new FormUrlEncodedContent(exchange));
        Assert.Equal(HttpStatusCode.OK, tokens.StatusCode);
        var tokenBody = await tokens.Content.ReadFromJsonAsync<JsonElement>();
        Token = tokenBody.GetProperty("access_token").GetString()!;
        RefreshToken = tokenBody.GetProperty("refresh_token").GetString()!;
        Api.DefaultRequestHeaders.Authorization = new("Bearer", Token);
        var account = await Api.GetFromJsonAsync<JsonElement>("/api/account");
        AccountId = account.GetProperty("id").GetGuid();
    }
    public async Task<string> Authorize(string verifier)
    {
        var challenge = Microsoft.IdentityModel.Tokens.Base64UrlEncoder.Encode(SHA256.HashData(System.Text.Encoding.ASCII.GetBytes(verifier)));
        var url = "/connect/authorize?client_id=apollo-desktop&response_type=code&scope=openid%20apollo%20offline_access&state=test-state&redirect_uri=" + Uri.EscapeDataString("http://127.0.0.1:52891/callback") + "&code_challenge_method=S256&code_challenge=" + challenge + "&device_key=" + DeviceProof.KeyId(Key.ExportSubjectPublicKeyInfo());
        var response = await Browser.GetAsync(url);
        Assert.Equal(HttpStatusCode.Redirect, response.StatusCode);
        var query = Microsoft.AspNetCore.WebUtilities.QueryHelpers.ParseQuery(response.Headers.Location!.Query);
        Assert.True(query.ContainsKey("code"), response.Headers.Location.ToString());
        return query["code"].ToString();
    }
    public async Task<SignedOperation> Proof(string purpose, object payload, ECDsa? signingKey = null)
    {
        var json = JsonSerializer.Serialize(payload, DeviceProof.Json);
        var response = await Api.PostAsJsonAsync("/api/devices/challenge", new ChallengeRequest(purpose, DeviceProof.Digest(json)));
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        var challenge = await response.Content.ReadFromJsonAsync<JsonElement>();
        var signature = (signingKey ?? Key).SignData(System.Text.Encoding.UTF8.GetBytes(challenge.GetProperty("message").GetString()!), HashAlgorithmName.SHA256, DSASignatureFormat.IeeeP1363FixedFieldConcatenation);
        return new(challenge.GetProperty("id").GetGuid(), Convert.ToBase64String(signature), json);
    }
    public async Task<HttpResponseMessage> Send(string purpose, string path, object payload) => await Api.PostAsJsonAsync(path, await Proof(purpose, payload));
    public async Task Register()
    {
        var response = await Send("register", "/api/devices/register", new RegisterDevice(Convert.ToBase64String(Key.ExportSubjectPublicKeyInfo()), "Test PC", "software"));
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        DeviceId = (await response.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("id").GetGuid();
    }
    public async Task Activate() => Assert.Equal(HttpStatusCode.OK, (await Send("activate", "/api/devices/activate", new DeviceAction(DeviceId))).StatusCode);
    public void Dispose() { Key.Dispose(); Browser.Dispose(); Api.Dispose(); }
}
