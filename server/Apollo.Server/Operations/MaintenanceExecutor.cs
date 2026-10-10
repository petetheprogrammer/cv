using System.Data;
using System.Text.Json;
using Apollo.Server.Data;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Infrastructure;
using Microsoft.EntityFrameworkCore.Migrations;
using Npgsql;

namespace Apollo.Server.Operations;

public sealed record MaintenanceRequest(int Schema, bool AllowAdditiveSchema, string[] Packages,
    string PublisherSpki, Guid AuditOwnerId, string ApprovalRun);
public sealed record RegisteredRelease(Guid Id, string Product, string Version, string Sha256, bool Created);
public sealed record MaintenanceResult(string[] MigrationsApplied, RegisteredRelease[] Releases, bool OriginalDataPreserved);

public static class MaintenanceExecutor
{
    public static ApolloDbContext Context(string connectionString) => new(new DbContextOptionsBuilder<ApolloDbContext>()
        .UseNpgsql(connectionString).UseOpenIddict().Options);

    public static async Task<MaintenanceResult> Apply(string connectionString, MaintenanceRequest request)
    {
        if (request.Schema != 1 || request.Packages is null || request.Packages.Length > 3
            || !System.Text.RegularExpressions.Regex.IsMatch(request.ApprovalRun ?? "", @"\A[1-9][0-9]{0,19}\z"))
            throw new MaintenanceFault("maintenance_request");
        // The host supplies the pinned publisher and audit owner from protected settings,
        // never from a remote request. Verify every package before connecting to PostgreSQL.
        var packages = request.Packages.Select(x => SignedRelease.Read(x, request.PublisherSpki)).ToArray();
        if (packages.Select(x => x.Product).Distinct().Count() != packages.Length)
            throw new MaintenanceFault("duplicate_product");
        await using var connection = new NpgsqlConnection(connectionString);
        await connection.OpenAsync();
        await using var transaction = await connection.BeginTransactionAsync(IsolationLevel.Serializable);
        await Execute(connection, transaction, "SET LOCAL lock_timeout='5s'; SET LOCAL statement_timeout='60s'; SET LOCAL TIME ZONE 'UTC'");
        var tables = await DatabaseSnapshot.Tables(connection, transaction);
        if (!tables.Contains("__EFMigrationsHistory")) throw new MaintenanceFault("schema_history_mismatch");
        // A short, bounded write freeze gives exact before/after evidence. Readers remain
        // available except during ALTER TABLE's own lock. Busy hosts fail before changes.
        await Execute(connection, transaction, "LOCK TABLE " + string.Join(",", tables.Select(t => "public." + DatabaseSnapshot.Quote(t)))
            + " IN SHARE ROW EXCLUSIVE MODE");
        await using var db = new ApolloDbContext(new DbContextOptionsBuilder<ApolloDbContext>()
            .UseNpgsql(connection).UseOpenIddict().Options);
        await db.Database.UseTransactionAsync(transaction);
        var compiled = SchemaCatalog.Migrations(db);
        var applied = (await db.Database.GetAppliedMigrationsAsync()).ToArray();
        var pending = SchemaCatalog.Pending(applied, compiled.Keys.ToArray());
        if (pending.Length != 0 && !request.AllowAdditiveSchema) throw new MaintenanceFault("schema_approval_required");
        if (pending.Any(id => !compiled[id].UpOperations.All(SchemaCatalog.Allowed)))
            throw new MaintenanceFault("schema_manual_review");
        if (packages.Length > 0 && !await db.Accounts.Join(db.Users, a => a.Id, u => u.Id, (a, u) => new { a, u })
            .AnyAsync(x => x.a.Id == request.AuditOwnerId && x.a.Role == AccountRole.Owner && x.a.DisabledAt == null
                && x.u.EmailConfirmed && x.u.TwoFactorEnabled))
            throw new MaintenanceFault("audit_owner_unavailable");
        var before = await DatabaseSnapshot.Capture(connection, transaction);
        var generator = db.GetService<IMigrationsSqlGenerator>();
        var history = db.GetService<IHistoryRepository>();
        foreach (var id in pending)
        {
            var migration = compiled[id];
            foreach (var command in generator.Generate(migration.UpOperations, migration.TargetModel))
            {
                if (command.TransactionSuppressed) throw new MaintenanceFault("schema_nontransactional");
                await Execute(connection, transaction, command.CommandText);
            }
            await Execute(connection, transaction, history.GetInsertScript(new HistoryRow(id,
                ProductInfo.GetVersion())));
        }
        var registered = new List<RegisteredRelease>();
        var auditIds = new List<string>();
        foreach (var package in packages)
        {
            var product = await db.Products.SingleOrDefaultAsync(x => x.Key == package.Product && x.IsActive)
                ?? throw new MaintenanceFault("product_unavailable");
            var existing = await db.ResourceReleases.SingleOrDefaultAsync(x => x.ProductId == product.Id && x.Version == package.Version);
            if (existing != null)
            {
                if (existing.RetiredAt != null || existing.Sha256 != package.Sha256 || existing.Channel != ReleaseChannel.Beta
                    || existing.ObjectKey != package.ObjectKey || existing.SizeBytes != package.SizeBytes)
                    throw new MaintenanceFault("release_metadata_conflict");
                registered.Add(new(existing.Id, package.Product, package.Version, package.Sha256, false));
                continue;
            }
            var release = new ResourceRelease { ProductId = product.Id, Version = package.Version,
                Channel = ReleaseChannel.Beta, Sha256 = package.Sha256, SizeBytes = package.SizeBytes,
                ObjectKey = package.ObjectKey, PublishedAt = DateTimeOffset.UtcNow };
            db.ResourceReleases.Add(release);
            var audit = new AdminAuditEvent { ActorAccountId = request.AuditOwnerId, Action = "release.register",
                SubjectType = "release", SubjectId = release.Id.ToString(),
                DataJson = JsonSerializer.Serialize(new { approvalRun = request.ApprovalRun, product = package.Product,
                    version = package.Version, sha256 = package.Sha256 }), OccurredAt = DateTimeOffset.UtcNow };
            db.AdminAuditEvents.Add(audit);
            await db.SaveChangesAsync();
            auditIds.Add(audit.Id.ToString(System.Globalization.CultureInfo.InvariantCulture));
            registered.Add(new(release.Id, package.Product, package.Version, package.Sha256, true));
        }
        var exclusions = new Dictionary<string, string[]> {
            ["__EFMigrationsHistory"] = pending,
            ["ResourceReleases"] = registered.Where(x => x.Created).Select(x => x.Id.ToString()).ToArray(),
            ["AdminAuditEvents"] = auditIds.ToArray()
        };
        DatabaseSnapshot.AssertEqual(before, await DatabaseSnapshot.Capture(connection, transaction, before, exclusions));
        await transaction.CommitAsync();
        return new(pending, registered.ToArray(), true);
    }

    internal static async Task Execute(NpgsqlConnection connection, NpgsqlTransaction transaction, string sql)
    {
        await using var command = new NpgsqlCommand(sql, connection, transaction) { CommandTimeout = 60 };
        await command.ExecuteNonQueryAsync();
    }
}
