using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Apollo.Server.Data;
using Apollo.Server.Operations;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Infrastructure;
using Microsoft.EntityFrameworkCore.Migrations;
using Microsoft.EntityFrameworkCore.Migrations.Operations;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class MaintenanceTests : IClassFixture<TestServer>
{
    private readonly TestServer server;
    public MaintenanceTests(TestServer server) => this.server = server;

    private static string Package(ECDsa key, string product, string version = "test.1")
    {
        var engine = product switch {
            "auto-swing" => ("apollo.mlb.calibrated/1","apollo.ball-detections/1","APSW/3"),
            "aim-engine" => ("apollo.aim.tracker/1","apollo.aim-detections/1","APAI/1"),
            _ => ("apollo.green.planner/1","apollo.meter-detections/1","APMG/1")
        };
        var payload = JsonSerializer.SerializeToUtf8Bytes(new { schema = 1, engine = engine.Item1,
            input = engine.Item2, output = engine.Item3, implementationSha256 = new string('a',64) });
        var manifest = JsonSerializer.SerializeToUtf8Bytes(new SortedDictionary<string,object> {
            ["packageId"]=product+".native",["payloadBytes"]=payload.Length,
            ["payloadSha256"]=Convert.ToHexStringLower(SHA256.HashData(payload)),["product"]=product,
            ["runtime"]="apollo-native-v1",["schema"]=1,["version"]=version
        });
        var signature = key.SignData([.. Encoding.ASCII.GetBytes("apollo-package-v1\n"), .. manifest],
            HashAlgorithmName.SHA256, DSASignatureFormat.IeeeP1363FixedFieldConcatenation);
        var bytes = new byte[10+manifest.Length+64+payload.Length];
        "APKG1\0"u8.CopyTo(bytes);
        BinaryPrimitives.WriteUInt32BigEndian(bytes.AsSpan(6), (uint)manifest.Length);
        manifest.CopyTo(bytes,10); signature.CopyTo(bytes,10+manifest.Length);
        payload.CopyTo(bytes,10+manifest.Length+64);
        return Convert.ToBase64String(bytes);
    }

    [Fact]
    public void Signed_descriptor_rejects_wrong_publisher_tampering_and_extra_bytes()
    {
        using var key = ECDsa.Create(ECCurve.NamedCurves.nistP256);
        using var wrong = ECDsa.Create(ECCurve.NamedCurves.nistP256);
        var pin = Convert.ToBase64String(key.ExportSubjectPublicKeyInfo());
        var package = Package(key,"aim-engine");
        Assert.Equal("aim-engine.native", SignedRelease.Read(package,pin).PackageId);
        Assert.Throws<MaintenanceFault>(() => SignedRelease.Read(package,Convert.ToBase64String(wrong.ExportSubjectPublicKeyInfo())));
        var changed = Convert.FromBase64String(package);
        changed[^2] ^= 1;
        Assert.Throws<MaintenanceFault>(() => SignedRelease.Read(Convert.ToBase64String(changed),pin));
        Assert.Throws<MaintenanceFault>(() => SignedRelease.Read(Convert.ToBase64String([..Convert.FromBase64String(package),0]),pin));
    }

    [Fact]
    public void Schema_gate_rejects_data_changes_destructive_operations_and_unknown_history()
    {
        Assert.True(SchemaCatalog.Allowed(new AddColumnOperation { Table="Test", Name="Note", IsNullable=true }));
        Assert.False(SchemaCatalog.Allowed(new AddColumnOperation { Table="Test", Name="Note", IsNullable=false }));
        Assert.False(SchemaCatalog.Allowed(new SqlOperation { Sql="DELETE FROM accounts" }));
        Assert.False(SchemaCatalog.Allowed(new DropColumnOperation { Table="Test", Name="Note" }));
        Assert.False(SchemaCatalog.Allowed(new CreateIndexOperation { Table="Test", Name="ix", IsUnique=true }));
        Assert.Throws<MaintenanceFault>(()=>SchemaCatalog.Pending(["unknown"],["a","b"]));
        Assert.Throws<MaintenanceFault>(()=>SchemaCatalog.Pending(["a","b"],["a"]));
        Assert.Equal(["b"],SchemaCatalog.Pending(["a"],["a","b"]));
    }

    [Fact]
    public async Task Registration_is_atomic_idempotent_and_preserves_customer_state()
    {
        using var owner = new Customer(server);
        await owner.Create(owner:true);
        await server.WithDb(async db => {
            var user = await db.Users.SingleAsync(x=>x.Id==owner.AccountId);
            user.EmailConfirmed=true; user.TwoFactorEnabled=true;
            await db.SaveChangesAsync();
        });
        using var key = ECDsa.Create(ECCurve.NamedCurves.nistP256);
        var pin = Convert.ToBase64String(key.ExportSubjectPublicKeyInfo());
        var version = "test."+Guid.NewGuid().ToString("N");
        var request = new MaintenanceRequest(1,false,[Package(key,"aim-engine",version)],pin,owner.AccountId,"123");
        var first = await MaintenanceExecutor.Apply(server.Connection,request);
        Assert.True(first.OriginalDataPreserved);
        Assert.True(Assert.Single(first.Releases).Created);
        var repeat = await MaintenanceExecutor.Apply(server.Connection,request);
        Assert.False(Assert.Single(repeat.Releases).Created);
        Assert.Equal(first.Releases[0].Id,repeat.Releases[0].Id);
        // First insert in this transaction must roll back if a later package conflicts.
        await server.WithDb(async db => {
            (await db.ResourceReleases.SingleAsync(x=>x.Id==first.Releases[0].Id)).RetiredAt=DateTimeOffset.UtcNow;
            await db.SaveChangesAsync();
        });
        var atomic = request with { Packages=[Package(key,"auto-green",version),request.Packages[0]] };
        Assert.Equal("release_metadata_conflict",(await Assert.ThrowsAsync<MaintenanceFault>(()=>
            MaintenanceExecutor.Apply(server.Connection,atomic))).Message);
        await server.WithDb(async db => {
            Assert.Equal(1,await db.ResourceReleases.CountAsync(x=>x.Version==version));
            Assert.Equal(1,await db.AdminAuditEvents.CountAsync(x=>x.Action=="release.register" && x.SubjectId==first.Releases[0].Id.ToString()));
        });
        Assert.Equal("audit_owner_unavailable",(await Assert.ThrowsAsync<MaintenanceFault>(()=>
            MaintenanceExecutor.Apply(server.Connection,request with { AuditOwnerId=Guid.NewGuid() }))).Message);
    }

    [Theory]
    [InlineData("ProtectedModelKeys")]
    [InlineData("CustomerActivity")]
    public async Task New_tables_require_separate_review_without_weakening_the_agent_schema_gate(string migrationName)
    {
        // Separate fixture because this test deliberately starts with the previous schema.
        var isolated = new TestServer();
        await isolated.InitializeAsync();
        try {
            await using var db = MaintenanceExecutor.Context(isolated.Connection);
            var migrations = SchemaCatalog.Migrations(db).Keys.ToArray();
            var index = Array.FindIndex(migrations, x => x.EndsWith("_" + migrationName, StringComparison.Ordinal));
            Assert.True(index > 0);
            await db.GetService<IMigrator>().MigrateAsync(migrations[index - 1]);
            var request = new MaintenanceRequest(1,false,[],"",Guid.Empty,"124");
            Assert.Equal("schema_approval_required",(await Assert.ThrowsAsync<MaintenanceFault>(()=>
                MaintenanceExecutor.Apply(isolated.Connection,request))).Message);
            Assert.Equal("schema_manual_review",(await Assert.ThrowsAsync<MaintenanceFault>(()=>
                MaintenanceExecutor.Apply(isolated.Connection,request with { AllowAdditiveSchema=true }))).Message);
            Assert.Equal(migrations[index..],(await db.Database.GetPendingMigrationsAsync()).ToArray());
            // Explicit migration is exercised only in this disposable database.
            // Host automation must continue to reject unreviewed new tables.
            await db.GetService<IMigrator>().MigrateAsync(migrations[^1]);
            Assert.Empty(await db.Database.GetPendingMigrationsAsync());
            Assert.Empty((await MaintenanceExecutor.Apply(isolated.Connection,request)).MigrationsApplied);
        } finally { await ((IAsyncLifetime)isolated).DisposeAsync(); }
    }
}
