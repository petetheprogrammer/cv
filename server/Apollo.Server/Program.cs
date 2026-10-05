using Apollo.Server.Configuration;
using Apollo.Server.Data;
using Microsoft.AspNetCore.Http.HttpResults;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Options;
using Apollo.Server.Security;
using Apollo.Server.Licensing;
using Apollo.Server.Diagnostics;
using System.Threading.RateLimiting;
using Microsoft.AspNetCore.RateLimiting;
using System.Security.Cryptography;
using System.Text.Json;

var builder = WebApplication.CreateBuilder(args);
var protectedConfig = Environment.GetEnvironmentVariable("APOLLO_SERVER_CONFIG");
if (!string.IsNullOrEmpty(protectedConfig))
{
    if (!Path.IsPathFullyQualified(protectedConfig)) throw new InvalidOperationException("APOLLO_SERVER_CONFIG must be absolute.");
    builder.Configuration.AddJsonFile(protectedConfig, optional: false, reloadOnChange: false).AddEnvironmentVariables();
}

builder.Host.UseWindowsService(options => options.ServiceName = "Apollo Backend");
builder.Services.AddProblemDetails();
builder.Services.AddControllersWithViews().AddJsonOptions(options => options.JsonSerializerOptions.UnmappedMemberHandling = System.Text.Json.Serialization.JsonUnmappedMemberHandling.Disallow);
builder.Services.ConfigureHttpJsonOptions(options => options.SerializerOptions.UnmappedMemberHandling = System.Text.Json.Serialization.JsonUnmappedMemberHandling.Disallow);
builder.WebHost.ConfigureKestrel(options => options.Limits.MaxRequestBodySize = 100 * 1024);
builder.Services.AddSingleton(TimeProvider.System);
var security = builder.Configuration.GetSection("Security").Get<SecurityOptions>() ?? new();
if (security.LeaseSeconds is < 30 or > 900 || security.RetentionDays is < 1 or > 365 || security.TransferCooldownSeconds < 0 || security.ReportLimitPerDay is < 1 or > 100)
    throw new InvalidOperationException("Security policy bounds are invalid.");
builder.Services.AddSingleton(security);
builder.AddApolloAuthentication(security);
Apollo.Server.Community.DiscordAuthentication.AddDiscordCommunity(builder, security);
builder.Services.AddSingleton<LeaseSigner>();
builder.Services.AddScoped<DeviceProof>();
builder.Services.AddScoped<LicenseService>();
builder.Services.AddScoped<SupportService>();
builder.Services.AddHostedService<RetentionWorker>();
builder.Services.AddRateLimiter(options =>
{
    options.RejectionStatusCode = StatusCodes.Status429TooManyRequests;
    options.AddPolicy("api", http => RateLimitPartition.GetFixedWindowLimiter(
        http.User.FindFirst("sub")?.Value ?? http.Connection.RemoteIpAddress?.ToString() ?? "unknown",
        _ => new FixedWindowRateLimiterOptions { PermitLimit = 60, Window = TimeSpan.FromMinutes(1), QueueLimit = 0 }));
    options.AddPolicy("browser", http => RateLimitPartition.GetFixedWindowLimiter(
        http.Connection.RemoteIpAddress?.ToString() ?? "unknown",
        _ => new FixedWindowRateLimiterOptions { PermitLimit = 60, Window = TimeSpan.FromMinutes(1), QueueLimit = 0 }));
});

builder.Services
    .AddOptions<ServerStorageOptions>()
    .Bind(builder.Configuration.GetSection(ServerStorageOptions.SectionName))
    .Validate(options => Path.IsPathFullyQualified(options.ArtifactRoot),
        "Storage:ArtifactRoot must be an absolute path.")
    .ValidateOnStart();

var connectionString = builder.Configuration.GetConnectionString("Apollo");
if (string.IsNullOrWhiteSpace(connectionString))
{
    throw new InvalidOperationException(
        "ConnectionStrings:Apollo is required. Supply it through the " +
        "ConnectionStrings__Apollo environment variable or another protected configuration provider.");
}

builder.Services.AddDbContext<ApolloDbContext>(options =>
    options.UseNpgsql(connectionString).UseOpenIddict());

var app = builder.Build();
if (args.Contains("--initialize", StringComparer.Ordinal))
{
    await AuthenticationSetup.InitializeAsync(app.Services, app.Configuration);
    return;
}

app.UseExceptionHandler();
app.Use(async (http, next) =>
{
    http.Response.Headers.CacheControl = "no-store";
    http.Response.Headers.ContentSecurityPolicy = "default-src 'self'; frame-ancestors 'none'; form-action 'self'; base-uri 'none'";
    http.Response.Headers.XContentTypeOptions = "nosniff";
    http.Response.Headers["Referrer-Policy"] = "no-referrer";
    try { await next(); }
    catch (ApiFault fault) { http.Response.StatusCode = fault.Status; await http.Response.WriteAsJsonAsync(new { error = fault.Code }); }
    catch (Exception fault) when (fault is JsonException or FormatException or CryptographicException or ArgumentException)
    { http.Response.StatusCode = 400; await http.Response.WriteAsJsonAsync(new { error = "invalid_request" }); }
});
app.UseStaticFiles();
app.UseRouting();
app.UseAuthentication();
app.UseAuthorization();
app.UseRateLimiter();
app.MapControllers();
var api = app.MapGroup("/api").RequireAuthorization("Api").RequireRateLimiting("api");
api.MapPost("/devices/challenge", (HttpContext http, ChallengeRequest body, DeviceProof proof) => proof.Challenge(http, body));
api.MapPost("/devices/register", (HttpContext http, SignedOperation body, LicenseService service) => service.Register(http, body));
api.MapPost("/devices/activate", (HttpContext http, SignedOperation body, LicenseService service) => service.Assign(http, body, false));
api.MapPost("/devices/transfer", (HttpContext http, SignedOperation body, LicenseService service) => service.Assign(http, body, true));
api.MapPost("/leases", (HttpContext http, SignedOperation body, LicenseService service) => service.Lease(http, body));
api.MapPost("/support/profiles", (HttpContext http, SignedOperation body, SupportService service) => service.Upload(http, body));
api.MapPost("/support/tickets", (HttpContext http, SignedOperation body, SupportService service) => service.Ticket(http, body));
api.MapPost("/support/revoke-sharing", (HttpContext http, SignedOperation body, SupportService service) => service.Sharing(http, body, "revoke-sharing"));
api.MapPost("/support/delete-reports", (HttpContext http, SignedOperation body, SupportService service) => service.Sharing(http, body, "delete-reports"));
api.MapPost("/support/accept-sharing", (HttpContext http, SignedOperation body, SupportService service) => service.Sharing(http, body, "accept-sharing"));
api.MapGet("/account", async (HttpContext http, ApolloDbContext db, TimeProvider clock) =>
{
    var id = DeviceProof.AccountId(http.User);
    var account = await db.Accounts.SingleOrDefaultAsync(x => x.Id == id && x.DisabledAt == null) ?? throw new ApiFault(403, "account_unavailable");
    var now = clock.GetUtcNow();
    var entitlements = await db.Entitlements.Where(x => x.AccountId == id && x.RevokedAt == null && x.StartsAt <= now && (x.ExpiresAt == null || x.ExpiresAt > now))
        .Select(x => new { product = x.Product.Key, x.ExpiresAt }).ToListAsync();
    return Results.Ok(new { account.Id, deviceId = DeviceProof.KeyClaim(http.User), sharingEnabled = ProfilePolicy.Accepted(account), policyVersion = ProfilePolicy.Version, entitlements, serverTime = now });
});
app.MapGet("/.well-known/apollo-lease-key", (LeaseSigner signer) => signer.PublicKey());

app.MapGet("/", () => TypedResults.Ok(new ServiceStatus(
    "apollo-backend",
    typeof(Program).Assembly.GetName().Version?.ToString() ?? "development")));

app.MapGet("/health/live", () => TypedResults.Ok(new HealthStatus("ok")));

app.MapGet("/health/ready", async Task<Results<Ok<HealthStatus>, StatusCodeHttpResult>> (
    ApolloDbContext database,
    IOptions<ServerStorageOptions> storage,
    ILogger<Program> logger,
    CancellationToken cancellationToken) =>
{
    try
    {
        if (!Directory.Exists(storage.Value.ArtifactRoot))
        {
            logger.LogWarning("Artifact storage is unavailable.");
            return TypedResults.StatusCode(StatusCodes.Status503ServiceUnavailable);
        }

        if (!await database.Database.CanConnectAsync(cancellationToken) || (await database.Database.GetPendingMigrationsAsync(cancellationToken)).Any())
        {
            logger.LogWarning("Database readiness check failed.");
            return TypedResults.StatusCode(StatusCodes.Status503ServiceUnavailable);
        }

        return TypedResults.Ok(new HealthStatus("ready"));
    }
    catch (Exception exception)
    {
        logger.LogWarning(exception, "A dependency readiness check failed.");
        return TypedResults.StatusCode(StatusCodes.Status503ServiceUnavailable);
    }
});

app.Run();

public partial class Program;

internal sealed record ServiceStatus(string Service, string Version);

internal sealed record HealthStatus(string Status);
