using Apollo.Server.Configuration;
using Apollo.Server.Data;
using Microsoft.AspNetCore.Http.HttpResults;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Options;

var builder = WebApplication.CreateBuilder(args);

builder.Host.UseWindowsService(options => options.ServiceName = "Apollo Backend");
builder.Services.AddProblemDetails();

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
    options.UseNpgsql(connectionString, npgsql =>
        npgsql.EnableRetryOnFailure(3, TimeSpan.FromSeconds(3), errorCodesToAdd: null)));

var app = builder.Build();

app.UseExceptionHandler();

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

        if (!await database.Database.CanConnectAsync(cancellationToken))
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

// Authentication, catalog, publishing, licensing, and billing routes are
// intentionally not exposed until their authorization policies are implemented.
app.Run();

public partial class Program;

internal sealed record ServiceStatus(string Service, string Version);

internal sealed record HealthStatus(string Status);
