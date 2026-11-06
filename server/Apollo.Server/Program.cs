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

// Fixed maintenance commands never start Kestrel, email/Discord workers or initialization.
if (args.FirstOrDefault() == "--maintenance")
{
    Environment.ExitCode = await Apollo.Server.Operations.MaintenanceCli.Run(args.Skip(1).ToArray());
    return;
}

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
builder.Services.AddSingleton<NativeSignInChecks>();
var security = builder.Configuration.GetSection("Security").Get<SecurityOptions>() ?? new();
if (security.LeaseSeconds is < 30 or > 900 || security.RetentionDays is < 1 or > 365 || security.TransferCooldownSeconds < 0 || security.ReportLimitPerDay is < 1 or > 100)
    throw new InvalidOperationException("Security policy bounds are invalid.");
builder.Services.AddSingleton(security);
var hosting = builder.Configuration.GetSection("PublicHosting").Get<PublicHosting>() ?? new();
hosting.Validate(security);
hosting.ValidateListeners(builder.Configuration);
builder.Services.AddSingleton(hosting);
var accountMail = builder.Configuration.GetSection("AccountMail").Get<AccountMailOptions>() ?? new();
accountMail.Validate();
if (hosting.Enabled && !accountMail.Enabled) throw new InvalidOperationException("Public hosting requires configured account email delivery.");
builder.Services.AddSingleton(accountMail);
builder.Services.AddScoped<AccountMail>();
builder.Services.AddHttpClient<AccountMailDispatcher>(client => client.Timeout = TimeSpan.FromSeconds(15))
    .ConfigurePrimaryHttpMessageHandler(() => new HttpClientHandler { AllowAutoRedirect = false }).RemoveAllLoggers();
builder.Services.AddHostedService<AccountMailWorker>();
builder.Services.AddScoped<RedemptionService>();
builder.AddApolloAuthentication(security);
Apollo.Server.Community.DiscordAuthentication.AddDiscordCommunity(builder, security);
builder.Services.AddSingleton<LeaseSigner>();
builder.Services.AddScoped<DeviceProof>();
builder.Services.AddScoped<LicenseService>();
builder.Services.AddScoped<ModelKeys>();
builder.Services.AddScoped<ModelDelivery>();
builder.Services.AddScoped<SupportService>();
builder.Services.AddScoped<ActivityService>();
builder.Services.AddHostedService<RetentionWorker>();
builder.Services.AddRateLimiter(options =>
{
    options.RejectionStatusCode = StatusCodes.Status429TooManyRequests;
    options.AddPolicy("redeem", http => RateLimitPartition.GetFixedWindowLimiter(
        http.User.FindFirst("sub")?.Value ?? http.User.FindFirst(System.Security.Claims.ClaimTypes.NameIdentifier)?.Value ?? http.Connection.RemoteIpAddress?.ToString() ?? "unknown",
        _ => new FixedWindowRateLimiterOptions { PermitLimit = 10, Window = TimeSpan.FromMinutes(1), QueueLimit = 0 }));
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

if (hosting.Enabled)
{
    using var scope = app.Services.CreateScope();
    var db = scope.ServiceProvider.GetRequiredService<ApolloDbContext>();
    if (!await db.Accounts.Join(db.Users, a => a.Id, u => u.Id, (a, u) => new { a, u })
        .AnyAsync(x => x.a.Role == AccountRole.Owner && x.a.DisabledAt == null && x.u.EmailConfirmed && x.u.TwoFactorEnabled))
        throw new InvalidOperationException("Enroll and verify an owner authenticator and email locally before enabling public hosting.");
}

app.UseExceptionHandler();
app.Use(async (http, next) =>
{
    var checks = http.RequestServices.GetRequiredService<NativeSignInChecks>();
    var method = http.Request.Method;
    var path = http.Request.Path.Value;
    var reference = http.Request.Headers["X-Apollo-SignIn-Reference"].ToString();
    http.Response.OnCompleted(() => {
        checks.Record(method, path, reference, http.Response.StatusCode);
        return Task.CompletedTask;
    });
    await next();
});
app.Use(async (http, next) =>
{
    if (!hosting.Accept(http)) { http.Response.StatusCode = 404; return; }
    await next();
});
app.UseWhen(PublicHosting.IsIngress, branch => branch.UseForwardedHeaders(PublicHosting.Forwarding()));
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
// Password resets/security-stamp changes invalidate both browser and native
// sessions. Existing signed run leases still follow their bounded expiry.
app.Use(async (http, next) =>
{
    if (hosting.RequireVerifiedEmail && http.User.Identity?.IsAuthenticated == true &&
        (http.User.FindFirst("sub") != null || http.GetEndpoint()?.Metadata.GetMetadata<Microsoft.AspNetCore.Authorization.IAuthorizeData>() != null))
    {
        var idText = http.User.FindFirst("sub")?.Value ?? http.User.FindFirst(System.Security.Claims.ClaimTypes.NameIdentifier)?.Value;
        var db = http.RequestServices.GetRequiredService<ApolloDbContext>();
        if (!Guid.TryParse(idText, out var uid) || !await db.Users.AnyAsync(u => u.Id == uid && u.EmailConfirmed))
        { http.Response.StatusCode = 403; return; }
    }
    if (http.User.Identity?.IsAuthenticated == true && http.User.FindFirst("sub") is { } subject)
    {
        using var scope = app.Services.CreateScope();
        var db = scope.ServiceProvider.GetRequiredService<ApolloDbContext>();
        if (!Guid.TryParse(subject.Value, out var id)) { http.Response.StatusCode = 401; return; }
        var user = await db.Users.FindAsync(id);
        if (user == null || http.User.FindFirst("astamp")?.Value != DeviceProof.Digest(user.SecurityStamp ?? "") ||
            hosting.RequireVerifiedEmail && !user.EmailConfirmed)
        { http.Response.StatusCode = 401; return; }
        if (NativeSessionPolicy.Bound(http.User) && !NativeSessionPolicy.Valid(http, http.User, http.RequestServices.GetRequiredService<TimeProvider>().GetUtcNow()))
        { http.Response.StatusCode = 401; await http.Response.WriteAsJsonAsync(new { error = "session_reauthentication_required" }); return; }
    }
    await next();
});
app.UseRateLimiter();
app.MapControllers();
var api = app.MapGroup("/api").RequireAuthorization("Api").RequireRateLimiting("api");
api.MapPost("/devices/challenge", (HttpContext http, ChallengeRequest body, DeviceProof proof) => proof.Challenge(http, body));
api.MapPost("/devices/register", (HttpContext http, SignedOperation body, LicenseService service) => service.Register(http, body));
api.MapPost("/devices/resume", (HttpContext http, SignedOperation body, LicenseService service) => service.Resume(http, body));
api.MapPost("/devices/activate", (HttpContext http, SignedOperation body, LicenseService service) => service.Assign(http, body, false));
api.MapPost("/devices/transfer", (HttpContext http, SignedOperation body, LicenseService service) => service.Assign(http, body, true));
api.MapPost("/leases", (HttpContext http, SignedOperation body, LicenseService service) => service.Lease(http, body));
api.MapPost("/models/key", (HttpContext http, SignedOperation body, ModelKeys models) => models.Release(http, body));
api.MapPost("/models/assignment", (HttpContext http, SignedOperation body, ModelDelivery models) => models.Resolve(http, body));
api.MapGet("/models/games", (HttpContext http, string clientVersion, ModelDelivery models) => models.Games(http, clientVersion));
api.MapPost("/menus/authorize", (HttpContext http, SignedOperation body, LicenseService service) => service.Menu(http, body));
api.MapPost("/keys/redeem", (HttpContext http, SignedOperation body, RedemptionService service) => service.Redeem(http, body)).RequireRateLimiting("redeem");
api.MapPost("/keys/activate", (HttpContext http, SignedOperation body, RedemptionService service) => service.Activate(http, body)).RequireRateLimiting("redeem");
api.MapPost("/support/profiles", (HttpContext http, SignedOperation body, SupportService service) => service.Upload(http, body));
api.MapPost("/activity", (HttpContext http, SignedOperation body, ActivityService service) => service.Report(http, body));
api.MapPost("/support/tickets", (HttpContext http, SignedOperation body, SupportService service) => service.Ticket(http, body));
api.MapPost("/support/revoke-sharing", (HttpContext http, SignedOperation body, SupportService service) => service.Sharing(http, body, "revoke-sharing"));
api.MapPost("/support/delete-reports", (HttpContext http, SignedOperation body, SupportService service) => service.Sharing(http, body, "delete-reports"));
api.MapPost("/support/accept-sharing", (HttpContext http, SignedOperation body, SupportService service) => service.Sharing(http, body, "accept-sharing"));
api.MapGet("/account", async (HttpContext http, ApolloDbContext db, TimeProvider clock) =>
{
    var id = DeviceProof.AccountId(http.User);
    var account = await db.Accounts.SingleOrDefaultAsync(x => x.Id == id && x.DisabledAt == null) ?? throw new ApiFault(403, "account_unavailable");
    var now = clock.GetUtcNow();
    var entitlements = await db.Entitlements.Where(x => x.AccountId == id && x.Product.IsActive && x.RevokedAt == null && x.StartsAt <= now && (x.ExpiresAt == null || x.ExpiresAt > now))
        .Select(x => new { product = x.Product.Key, x.ExpiresAt }).ToListAsync();
    var key = DeviceProof.KeyClaim(http.User);
    var device = await db.DeviceRegistrations.SingleOrDefaultAsync(x => x.AccountId == id && x.KeyThumbprint == key && x.RevokedAt == null);
    var assignment = await db.DeviceAssignments.SingleOrDefaultAsync(x => x.AccountId == id);
    return Results.Ok(new { account.Id, account.Email, deviceId = key,
        activeHere = device != null && assignment?.DeviceRegistrationId == device.Id,
        needsTransfer = assignment != null && (device == null || assignment.DeviceRegistrationId != device.Id),
        executableAfter = assignment?.ExecutableAfter,
        sharingEnabled = ProfilePolicy.Accepted(account), policyVersion = ProfilePolicy.Version, entitlements, serverTime = now });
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
