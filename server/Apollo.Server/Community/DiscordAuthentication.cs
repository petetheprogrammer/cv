using System.Net.Http.Headers;
using System.Security.Claims;
using System.Text.Json;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Identity;

namespace Apollo.Server.Community;

public static class DiscordAuthentication
{
    public const string Scheme = "DiscordLink";
    public const string UserIdClaim = "discord_user_id";

    public static void AddDiscordCommunity(this WebApplicationBuilder builder, SecurityOptions security)
    {
        var config = builder.Configuration.GetSection("Discord").Get<DiscordOptions>() ?? new();
        config.Validate();
        builder.Services.AddSingleton(config);
        builder.Services.AddAuthorization(options => options.AddPolicy("Community", policy =>
            policy.AddAuthenticationSchemes(IdentityConstants.ApplicationScheme).RequireAuthenticatedUser()));
        builder.Services.AddScoped<CommunityAccess>();
        builder.Services.AddScoped<DiscordLinkService>();
        builder.Services.AddScoped<DiscordReconciler>();
        builder.Services.AddSingleton(services => new DiscordApi(new HttpClient(new SocketsHttpHandler { AllowAutoRedirect = false })
            { Timeout = TimeSpan.FromSeconds(10) }, config, services.GetRequiredService<TimeProvider>()));
        builder.Services.AddHostedService<DiscordWorker>();
        if (!config.Enabled) return;

        // Prevent request-start/finish URL logging of OAuth callback codes/state.
        builder.Logging.AddFilter("Microsoft.AspNetCore.Hosting.Diagnostics", LogLevel.Warning);
        builder.Logging.AddFilter("Microsoft.AspNetCore.Authentication", LogLevel.Warning);
        builder.Services.AddAuthentication().AddOAuth(Scheme, options =>
        {
            options.SignInScheme = IdentityConstants.ExternalScheme;
            options.ClientId = config.ClientId;
            options.ClientSecret = config.ClientSecret;
            options.CallbackPath = "/community/callback";
            options.AuthorizationEndpoint = "https://discord.com/oauth2/authorize";
            options.TokenEndpoint = "https://discord.com/api/oauth2/token";
            options.UserInformationEndpoint = "https://discord.com/api/v10/users/@me";
            options.Scope.Clear();
            options.Scope.Add("identify"); // User joins via invite; no permission to join on their behalf.
            options.SaveTokens = false;
            options.RemoteAuthenticationTimeout = TimeSpan.FromMinutes(5);
            options.CorrelationCookie.SecurePolicy = CookieSecurePolicy.Always;
            options.BackchannelTimeout = TimeSpan.FromSeconds(10);
            options.BackchannelHttpHandler = new SocketsHttpHandler { AllowAutoRedirect = false };
            options.Events.OnRedirectToAuthorizationEndpoint = context =>
            {
                // Do not derive a provider redirect from an untrusted Host header.
                var issuer = new Uri(security.Issuer);
                if (context.Request.Scheme != "https" || !string.Equals(context.Request.Host.Value, issuer.Authority, StringComparison.OrdinalIgnoreCase))
                    context.Response.StatusCode = 400;
                else context.Response.Redirect(context.RedirectUri);
                return Task.CompletedTask;
            };
            options.Events.OnCreatingTicket = async context =>
            {
                using var request = new HttpRequestMessage(HttpMethod.Get, context.Options.UserInformationEndpoint);
                request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", context.AccessToken);
                using var response = await context.Backchannel.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, context.HttpContext.RequestAborted);
                if (!response.IsSuccessStatusCode) throw new InvalidOperationException("Discord identity unavailable.");
                await response.Content.LoadIntoBufferAsync(16 * 1024, context.HttpContext.RequestAborted);
                using var json = JsonDocument.Parse(await response.Content.ReadAsByteArrayAsync(context.HttpContext.RequestAborted));
                var id = json.RootElement.GetProperty("id").GetString();
                if (!DiscordOptions.Snowflake(id) || json.RootElement.TryGetProperty("bot", out var bot) && bot.GetBoolean())
                    throw new InvalidOperationException("Discord identity unavailable.");
                context.Identity!.AddClaim(new Claim(UserIdClaim, id!));
            };
            options.Events.OnTicketReceived = async context =>
            {
                // This is account linking, NEVER a new Apollo login or an email match.
                var session = await context.HttpContext.AuthenticateAsync(IdentityConstants.ApplicationScheme);
                var current = session.Principal?.FindFirstValue(ClaimTypes.NameIdentifier);
                var expected = context.Properties?.GetString("apollo_account");
                var nonce = context.Properties?.GetString("link_nonce");
                var discordId = context.Principal?.FindFirstValue(UserIdClaim);
                var linked = session.Succeeded && current == expected && Guid.TryParse(current, out var accountId)
                    && nonce is not null && discordId is not null
                    && await context.HttpContext.RequestServices.GetRequiredService<DiscordLinkService>().Complete(accountId, nonce, discordId);
                context.HandleResponse();
                context.Response.Redirect(linked ? "/community?result=linked" : "/community?result=link_failed");
            };
            options.Events.OnRemoteFailure = context =>
            {
                context.HandleResponse();
                context.Response.Redirect("/community?result=link_failed");
                return Task.CompletedTask;
            };
        });
    }
}
