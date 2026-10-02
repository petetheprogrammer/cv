using System.Text.Json;
using System.Text.RegularExpressions;
using Apollo.Server.Security;

namespace Apollo.Server.Diagnostics;

public sealed record TechnicalProfile(
    int SchemaVersion, Guid DeviceId, DateTimeOffset CollectedAt,
    string WindowsVersion, string WindowsBuild, string Architecture, string Cpu, long? RamBytes,
    string Gpu, string GpuDriver, string CudaRuntime, string DependencyVersions,
    string ApolloVersion, string ScriptId, string ScriptVersion, string ModelId, string ModelVersion,
    string CaptureDevice, string CaptureDriver, string CaptureConfiguration, string TitanFirmware,
    string TitanConnection, string[] Paths, DiagnosticEvent[] Events);
public sealed record DiagnosticEvent(string Code, string Component, DateTimeOffset At);

public static partial class ProfilePolicy
{
    public const string Version = "apollo-profile/2";
    public static bool Accepted(Data.Account account) => account.DiagnosticsAcceptedAt is not null && account.DiagnosticsPolicyVersion == Version;
    public static void RequireAcceptance(Data.Account account)
    {
        if (!Accepted(account)) throw new ApiFault(403, "profile_acceptance_required");
    }
    private static readonly HashSet<string> Components = ["capture", "vision", "model", "script", "titan", "account", "updater", "support"];
    [GeneratedRegex(@"(?i)(bearer\s+\S+|(?:password|token|secret|api[_-]?key)\s*[:=]\s*[^\s;,]+|gh[pousr]_[a-z0-9]+|sk_(?:live|test)_[a-z0-9]+|[a-z0-9._%+-]+@[a-z0-9.-]+\.[a-z]{2,})")]
    private static partial Regex Secrets();
    [GeneratedRegex(@"(?i)([a-z]:[\\/]users[\\/])[^\\/]+")]
    private static partial Regex UserDirectory();
    [GeneratedRegex("^[A-Z][A-Z0-9_]{1,63}$")]
    private static partial Regex ErrorCode();

    public static string Sanitize(string value, int max = 256)
    {
        if (value is null || value.Length > max || value.Any(c => char.IsControl(c) && c != '\n')) throw new ApiFault(400, "invalid_diagnostic_field");
        return Secrets().Replace(UserDirectory().Replace(value, "%USERPROFILE%"), "[redacted]");
    }

    public static TechnicalProfile Validate(TechnicalProfile p, DateTimeOffset now)
    {
        if (p.SchemaVersion != 1 || p.DeviceId == Guid.Empty || p.CollectedAt < now.AddDays(-7) || p.CollectedAt > now.AddMinutes(5) ||
            p.RamBytes is < 0 or > 1L << 50 || p.Paths is null || p.Paths.Length > 12 || p.Events is null || p.Events.Length > 100)
            throw new ApiFault(400, "invalid_profile");
        var cleaned = p with
        {
            WindowsVersion = Sanitize(p.WindowsVersion), WindowsBuild = Sanitize(p.WindowsBuild, 128), Architecture = Sanitize(p.Architecture, 32),
            Cpu = Sanitize(p.Cpu), Gpu = Sanitize(p.Gpu), GpuDriver = Sanitize(p.GpuDriver, 128),
            CudaRuntime = Sanitize(p.CudaRuntime, 128), DependencyVersions = Sanitize(p.DependencyVersions, 1000), ApolloVersion = Sanitize(p.ApolloVersion, 64),
            ScriptId = Sanitize(p.ScriptId, 128), ScriptVersion = Sanitize(p.ScriptVersion, 128), ModelId = Sanitize(p.ModelId, 128), ModelVersion = Sanitize(p.ModelVersion, 128),
            CaptureDevice = Sanitize(p.CaptureDevice), CaptureDriver = Sanitize(p.CaptureDriver, 128), CaptureConfiguration = Sanitize(p.CaptureConfiguration),
            TitanFirmware = Sanitize(p.TitanFirmware, 128), TitanConnection = Sanitize(p.TitanConnection, 64),
            Paths = p.Paths.Select(x => Sanitize(x, 1024)).ToArray()
        };
        foreach (var e in p.Events)
            if (e is null || e.Code is null || !ErrorCode().IsMatch(e.Code) || !Components.Contains(e.Component) || e.At > now.AddMinutes(5) || e.At < now.AddDays(-7))
                throw new ApiFault(400, "invalid_diagnostic_event");
        if (new[] { p.WindowsVersion, p.WindowsBuild, p.Architecture, p.Cpu, p.Gpu, p.ApolloVersion }.Any(string.IsNullOrWhiteSpace))
            throw new ApiFault(400, "required_profile_field_missing_use_unknown");
        return cleaned;
    }
}
