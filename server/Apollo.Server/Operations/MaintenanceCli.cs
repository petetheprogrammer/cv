using System.Data;
using System.Diagnostics;
using System.Text.Json;
using System.Text.Json.Serialization;
using Npgsql;

namespace Apollo.Server.Operations;

public static class MaintenanceCli
{
    public static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web) {
        WriteIndented = true, UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow
    };

    public static async Task<int> Run(string[] args)
    {
        try
        {
            switch (args)
            {
                case ["catalog", var output]:
                    await using (var db = MaintenanceExecutor.Context("Host=127.0.0.1;Port=1;Database=design_only;Username=unused"))
                        WriteNew(output, SchemaCatalog.Describe(db));
                    break;
                case ["apply", var config, var requestFile, var receipt]:
                    if (!Path.IsPathFullyQualified(receipt) || File.Exists(receipt))
                        throw new MaintenanceFault("receipt_exists");
                    var request = Read<MaintenanceRequest>(requestFile, 65536);
                    WriteNew(receipt, await MaintenanceExecutor.Apply(Connection(config), request));
                    break;
                case ["backup", var config, var pgBin, var dump, var snapshot]:
                    await Backup(Connection(config), pgBin, dump, snapshot);
                    break;
                case ["verify-restore", var config, var snapshot]:
                    await using (var connection = new NpgsqlConnection(Connection(config)))
                    {
                        await connection.OpenAsync();
                        await using var transaction = await connection.BeginTransactionAsync(IsolationLevel.RepeatableRead);
                        await MaintenanceExecutor.Execute(connection, transaction, "SET TRANSACTION READ ONLY; SET LOCAL TIME ZONE 'UTC'");
                        var expected = Read<TableSnapshot[]>(snapshot, 4 * 1024 * 1024);
                        DatabaseSnapshot.AssertEqual(expected, await DatabaseSnapshot.Capture(connection, transaction));
                        await transaction.CommitAsync();
                    }
                    break;
                default: throw new MaintenanceFault("maintenance_arguments");
            }
            Console.WriteLine("{\"status\":\"ok\"}");
            return 0;
        }
        catch (Exception error)
        {
            // Connection strings, customer rows and PostgreSQL errors stay off remote logs.
            var code = error is MaintenanceFault fault ? fault.Message : "maintenance_failed";
            Console.Error.WriteLine(JsonSerializer.Serialize(new { error = code }));
            return 1;
        }
    }

    internal static T Read<T>(string file, long limit)
    {
        if (!Path.IsPathFullyQualified(file) || new FileInfo(file).Length > limit)
            throw new MaintenanceFault("maintenance_file");
        return JsonSerializer.Deserialize<T>(File.ReadAllText(file), Json) ?? throw new MaintenanceFault("maintenance_file");
    }

    internal static string Connection(string config)
    {
        if (!Path.IsPathFullyQualified(config) || new FileInfo(config).Length > 1024 * 1024)
            throw new MaintenanceFault("maintenance_config");
        using var document = JsonDocument.Parse(File.ReadAllText(config));
        return document.RootElement.GetProperty("ConnectionStrings").GetProperty("Apollo").GetString()
            ?? throw new MaintenanceFault("maintenance_config");
    }

    internal static void WriteNew<T>(string file, T value)
    {
        if (!Path.IsPathFullyQualified(file)) throw new MaintenanceFault("maintenance_file");
        using var stream = new FileStream(file, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        JsonSerializer.Serialize(stream, value, Json);
        stream.Flush(true);
    }

    private static async Task Backup(string connectionString, string pgBin, string dump, string snapshot)
    {
        if (!Path.IsPathFullyQualified(pgBin) || !Path.IsPathFullyQualified(dump) || !Path.IsPathFullyQualified(snapshot)
            || File.Exists(dump) || File.Exists(snapshot)) throw new MaintenanceFault("backup_path");
        await using var connection = new NpgsqlConnection(connectionString);
        await connection.OpenAsync();
        await using var transaction = await connection.BeginTransactionAsync(IsolationLevel.RepeatableRead);
        await MaintenanceExecutor.Execute(connection, transaction, "SET TRANSACTION READ ONLY; SET LOCAL TIME ZONE 'UTC'");
        await using var export = new NpgsqlCommand("SELECT pg_export_snapshot()", connection, transaction);
        var snapshotId = (string)(await export.ExecuteScalarAsync())!;
        var data = await DatabaseSnapshot.Capture(connection, transaction);
        var config = new NpgsqlConnectionStringBuilder(connectionString);
        if (string.IsNullOrWhiteSpace(config.Host) || string.IsNullOrWhiteSpace(config.Username)
            || string.IsNullOrWhiteSpace(config.Database)) throw new MaintenanceFault("backup_connection");
        var start = new ProcessStartInfo(Path.Combine(pgBin, OperatingSystem.IsWindows() ? "pg_dump.exe" : "pg_dump")) {
            UseShellExecute = false, CreateNoWindow = true, WindowStyle = ProcessWindowStyle.Hidden,
            RedirectStandardError = true, RedirectStandardOutput = true
        };
        foreach (var arg in new[] { "-h", config.Host, "-p", config.Port.ToString(), "-U", config.Username!,
            "-d", config.Database!, "-w", "-Fc", "--snapshot", snapshotId, "-f", dump })
            start.ArgumentList.Add(arg);
        start.Environment["PGPASSWORD"] = config.Password ?? "";
        using var process = Process.Start(start) ?? throw new MaintenanceFault("backup_start");
        var stdout = process.StandardOutput.ReadToEndAsync();
        var stderr = process.StandardError.ReadToEndAsync();
        using var deadline = new CancellationTokenSource(TimeSpan.FromMinutes(2));
        try { await process.WaitForExitAsync(deadline.Token); }
        catch (OperationCanceledException) { process.Kill(true); await process.WaitForExitAsync(); throw new MaintenanceFault("backup_timeout"); }
        await stdout; await stderr; // Drained but never emitted: errors can contain private details.
        if (process.ExitCode != 0) throw new MaintenanceFault("backup_failed");
        WriteNew(snapshot, data);
        await transaction.CommitAsync();
    }
}
