using Apollo.Server.Data;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Infrastructure;
using Microsoft.EntityFrameworkCore.Migrations;
using Microsoft.EntityFrameworkCore.Migrations.Operations;

namespace Apollo.Server.Operations;

public sealed record SchemaStep(string Id, bool Automatic, string[] Changes);

public static class SchemaCatalog
{
    public static SortedDictionary<string, Migration> Migrations(ApolloDbContext db)
    {
        var assembly = db.GetService<IMigrationsAssembly>();
        return new(assembly.Migrations.ToDictionary(x => x.Key,
            x => assembly.CreateMigration(x.Value, db.Database.ProviderName!)), StringComparer.Ordinal);
    }

    // Automatic upgrades must remain compatible with the previous executable.
    // Raw SQL, data edits, drops, renames and alterations always require separate review.
    public static bool Allowed(MigrationOperation operation) => operation switch {
        AddColumnOperation c => c.IsNullable && c.DefaultValue is null && c.DefaultValueSql is null
            && c.ComputedColumnSql is null && !c.IsRowVersion && c.Table != "__EFMigrationsHistory"
            && (c.Schema is null or "public") && !c.GetAnnotations().Any(),
        CreateIndexOperation i => !i.IsUnique && !i.IsDestructiveChange && (i.Schema is null or "public")
            && i.Table != "__EFMigrationsHistory" && !i.GetAnnotations().Any(),
        _ => false
    };

    public static SchemaStep[] Describe(ApolloDbContext db) => Migrations(db).Select(x => new SchemaStep(
        x.Key, x.Value.UpOperations.All(Allowed), x.Value.UpOperations.Select(o => o switch {
            AddColumnOperation c => $"Add {(c.IsNullable ? "nullable" : "required")} column {c.Table}.{c.Name}",
            CreateIndexOperation i => $"Create {(i.IsUnique ? "unique" : "non-unique")} index {i.Name}",
            _ => o.GetType().Name
        }).ToArray())).ToArray();

    public static string[] Pending(string[] applied, string[] compiled)
    {
        if (applied.Length == 0 || applied.Length > compiled.Length || !compiled.Take(applied.Length).SequenceEqual(applied))
            throw new MaintenanceFault("schema_history_mismatch");
        return compiled.Skip(applied.Length).ToArray();
    }
}
