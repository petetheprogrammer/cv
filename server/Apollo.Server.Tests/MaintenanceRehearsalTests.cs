using System.Diagnostics;
using System.Text.Json;
using Apollo.Server.Operations;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class MaintenanceRehearsalTests : IClassFixture<TestServer>
{
    private readonly TestServer server;
    public MaintenanceRehearsalTests(TestServer server) => this.server = server;

    [MaintenanceWindowsFact]
    public async Task Real_dump_restore_and_installed_wrapper_rehearse_before_apply()
    {
        var repo = Environment.GetEnvironmentVariable("APOLLO_TEST_REPO")!;
        var pg = Environment.GetEnvironmentVariable("APOLLO_TEST_POSTGRES")!;
        var candidate = Path.Combine(repo,"server","Apollo.Server","bin","Release","net10.0","Apollo.Server.exe");
        Assert.True(File.Exists(candidate));
        File.WriteAllText(Path.Combine(server.Root,"apollo-staging.json"),
            JsonSerializer.Serialize(new { ConnectionStrings = new { Apollo=server.Connection } }));
        var start = new ProcessStartInfo("powershell.exe") {
            UseShellExecute=false, CreateNoWindow=true, WindowStyle=ProcessWindowStyle.Hidden,
            RedirectStandardOutput=true, RedirectStandardError=true
        };
        foreach (var argument in new[] { "-NoProfile","-ExecutionPolicy","Bypass","-File",
            Path.Combine(repo,"server","scripts","deployment","Test-MaintenanceFixture.ps1"),
            "-Root",server.Root,"-PostgresRoot",pg,"-Candidate",candidate })
            start.ArgumentList.Add(argument);
        start.Environment["DOTNET_ROOT"]=Path.GetDirectoryName(Environment.GetEnvironmentVariable("APOLLO_TEST_DOTNET"))!;
        using var process = Process.Start(start)!;
        var output=process.StandardOutput.ReadToEndAsync();
        var error=process.StandardError.ReadToEndAsync();
        using var timeout=new CancellationTokenSource(TimeSpan.FromMinutes(4));
        try { await process.WaitForExitAsync(timeout.Token); }
        catch { process.Kill(true); throw; }
        var messages=await output+await error;
        Assert.True(process.ExitCode==0,messages);
        using var receipt=JsonDocument.Parse(File.ReadAllText(Path.Combine(server.Root,"backup","receipt.json")));
        Assert.True(receipt.RootElement.GetProperty("restoreTested").GetBoolean());
        using var applied=JsonDocument.Parse(File.ReadAllText(Path.Combine(server.Root,"backup","applied.json")));
        Assert.True(applied.RootElement.GetProperty("originalDataPreserved").GetBoolean());
        Assert.True(File.Exists(Path.Combine(server.Root,"agent","maintenance.json")));
        // Snapshot mismatch must fail; backup/restore success is not inferred from an archive listing.
        var snapshot=JsonSerializer.Deserialize<TableSnapshot[]>(File.ReadAllText(Path.Combine(server.Root,"backup","snapshot.json")),MaintenanceCli.Json)!;
        Assert.Throws<MaintenanceFault>(()=>DatabaseSnapshot.AssertEqual(snapshot,
            snapshot.Select((t,i)=>i==0 ? t with {Rows=t.Rows+1} : t).ToArray()));
    }
}

public sealed class MaintenanceWindowsFactAttribute : FactAttribute
{
    public MaintenanceWindowsFactAttribute()
    {
        if (!OperatingSystem.IsWindows()) Skip="Operational Windows wrapper is exercised by the Windows verification job.";
        else if (string.IsNullOrEmpty(Environment.GetEnvironmentVariable("APOLLO_TEST_POSTGRES")))
            Skip="Requires Test-Backend.ps1 and its isolated PostgreSQL tools.";
    }
}
