using System.Net;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace Apollo.UpdateHost;

public sealed record HostSettings(string Root, int Port, bool AllowUnsignedBeta = false);

public static class Program
{
    public static async Task Main(string[] args)
    {
        // No command line, environment URL, database, appsettings or forwarded-header configuration.
        // The protected file contains a publication root, loopback port and explicit beta opt-in.
        var path = Environment.GetEnvironmentVariable("APOLLO_UPDATE_HOST_CONFIG");
        if (string.IsNullOrEmpty(path) || !Path.IsPathFullyQualified(path))
            throw new InvalidOperationException("An absolute update-host configuration path is required.");
        var settings = JsonSerializer.Deserialize<HostSettings>(File.ReadAllText(path), Publication.Json)
            ?? throw new InvalidDataException("Missing update-host settings.");
        if (settings.Port < 1024 || settings.Port > 65535)
            throw new InvalidDataException("Use an unprivileged loopback port.");
        using var publication = new Publication(settings.Root, settings.AllowUnsignedBeta);
        if (args.SequenceEqual(new[] { "--check" })) return;
        if (args.Length != 0) throw new InvalidOperationException("Unsupported update-host arguments.");
        var builder = WebApplication.CreateSlimBuilder(new WebApplicationOptions { Args = [] });
        builder.Configuration.Sources.Clear();
        builder.Logging.ClearProviders(); // Never log requests, Access cookies, tokens or local paths.
        builder.Services.AddWindowsService(o => o.ServiceName = settings.AllowUnsignedBeta ? "SleetVisionUpdateBeta" : "SleetVisionUpdateStaging");
        builder.WebHost.ConfigureKestrel(o => {
            o.AddServerHeader = false;
            o.Limits.MaxRequestBodySize = 0;
            o.Limits.MaxConcurrentConnections = 32;
            o.Listen(IPAddress.Loopback, settings.Port);
        });
        var app = builder.Build();
        app.Run(publication.Handle);
        await app.RunAsync();
    }
}
