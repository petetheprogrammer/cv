using System.Net;
using System.Text.Json;
using Apollo.Server.Community;
using Microsoft.AspNetCore.Authentication.OAuth;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.DependencyInjection.Extensions;
using Microsoft.Extensions.Hosting;

namespace Apollo.Server.Tests;

public sealed class DiscordTestServer : TestServer
{
    public readonly FakeDiscord Discord = new();
    protected override IHost CreateHost(IHostBuilder builder)
    {
        builder.ConfigureHostConfiguration(c => c.AddInMemoryCollection(new Dictionary<string, string?>
        {
            ["Discord:Enabled"] = "true", ["Discord:ClientId"] = "100000000000000001",
            ["Discord:ClientSecret"] = "fixture-client-secret", ["Discord:BotToken"] = "fixture-bot-token",
            ["Discord:GuildId"] = FakeDiscord.Guild, ["Discord:SubscriberRoleId"] = FakeDiscord.Role,
            ["Discord:InviteUrl"] = "https://discord.gg/testonly"
        }));
        return base.CreateHost(builder);
    }
    protected override void ConfigureWebHost(IWebHostBuilder builder)
    {
        base.ConfigureWebHost(builder);
        builder.ConfigureTestServices(services =>
        {
            foreach (var worker in services.Where(s => s.ServiceType == typeof(IHostedService) && s.ImplementationType == typeof(DiscordWorker)).ToArray()) services.Remove(worker);
            services.Replace(ServiceDescriptor.Singleton(sp => new DiscordApi(new HttpClient(Discord, false),
                sp.GetRequiredService<DiscordOptions>(), Clock)));
            services.Configure<OAuthOptions>(DiscordAuthentication.Scheme, o => o.BackchannelHttpHandler = Discord);
        });
    }
}

public sealed class FakeDiscord : HttpMessageHandler
{
    public const string Guild = "100000000000000002";
    public const string Role = "100000000000000003";
    public const string OtherRole = "100000000000000004";
    public string UserId = "100000000000000005";
    public readonly HashSet<string> Roles = [OtherRole];
    public bool Member = true;
    public bool Pending;
    public bool ManagedRole;
    public string Permissions = "0";
    public HttpStatusCode? Failure;
    public bool UnknownGuild;
    public int Calls;
    public int Writes;
    public int IdentityCalls;
    public readonly List<string> Paths = [];
    private readonly System.Collections.Concurrent.ConcurrentDictionary<string, bool> usedCodes = new();

    protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
    {
        var uri = request.RequestUri!;
        if (uri.Host != "discord.com" || uri.Scheme != "https") throw new InvalidOperationException("Unexpected external request.");
        var path = uri.AbsolutePath;
        if (path == "/api/oauth2/token")
        {
            var form = Microsoft.AspNetCore.WebUtilities.QueryHelpers.ParseQuery(await request.Content!.ReadAsStringAsync(cancellationToken));
            if (request.Method != HttpMethod.Post || !usedCodes.TryAdd(form["code"].ToString(), true)) return Json(new { error = "invalid_grant" }, HttpStatusCode.BadRequest);
            return Json(new { access_token = "fixture-user-token", refresh_token = "fixture-refresh-token", token_type = "Bearer", expires_in = 3600, scope = "identify" });
        }
        if (path == "/api/v10/users/@me")
        {
            IdentityCalls++;
            Xunit.Assert.Equal("Bearer fixture-user-token", request.Headers.Authorization!.ToString());
            return Json(new { id = UserId, username = "ignored-profile", email = "must-not-store@example.test" });
        }
        Calls++;
        Paths.Add(path);
        Xunit.Assert.Equal("Bot fixture-bot-token", request.Headers.Authorization!.ToString());
        if (Failure is { } status) return Json(new { code = 0, message = "provider text must not reach customers", retry_after = 120 }, status);
        if (UnknownGuild) return Json(new { code = 10004 }, HttpStatusCode.NotFound);
        if (path == $"/api/v10/guilds/{Guild}/roles")
            return Json(new[] { new { id = Role, managed = ManagedRole, permissions = Permissions } });
        if (path.StartsWith($"/api/v10/guilds/{Guild}/members/", StringComparison.Ordinal))
        {
            if (!Member) return Json(new { code = 10007 }, HttpStatusCode.NotFound);
            if (request.Method == HttpMethod.Get) return Json(new { roles = Roles.ToArray(), pending = Pending });
            Xunit.Assert.EndsWith("/roles/" + Role, path);
            Writes++;
            if (request.Method == HttpMethod.Put) Roles.Add(Role);
            else if (request.Method == HttpMethod.Delete) Roles.Remove(Role);
            else throw new InvalidOperationException("Must not overwrite member roles or kick.");
            return new HttpResponseMessage(HttpStatusCode.NoContent);
        }
        throw new InvalidOperationException("Unexpected Discord path.");
    }

    private static HttpResponseMessage Json(object value, HttpStatusCode status = HttpStatusCode.OK)
        => new(status) { Content = new StringContent(JsonSerializer.Serialize(value), System.Text.Encoding.UTF8, "application/json") };
}
