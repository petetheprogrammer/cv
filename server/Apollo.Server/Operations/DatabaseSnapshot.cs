using System.Security.Cryptography;
using System.Text;
using Npgsql;

namespace Apollo.Server.Operations;

public sealed record ColumnShape(string Name, string Type, bool NotNull, string? Default);
public sealed record TableSnapshot(string Name, ColumnShape[] Columns, long Rows, string Digest);

public static class DatabaseSnapshot
{
    public static string Quote(string name) => "\"" + name.Replace("\"", "\"\"") + "\"";

    public static async Task<string[]> Tables(NpgsqlConnection connection, NpgsqlTransaction transaction)
    {
        await using var command = new NpgsqlCommand(
            "SELECT tablename FROM pg_tables WHERE schemaname='public' ORDER BY tablename COLLATE \"C\"", connection, transaction);
        await using var reader = await command.ExecuteReaderAsync();
        var tables = new List<string>();
        while (await reader.ReadAsync()) tables.Add(reader.GetString(0));
        return tables.ToArray();
    }

    public static async Task<TableSnapshot[]> Capture(NpgsqlConnection connection, NpgsqlTransaction transaction,
        TableSnapshot[]? original = null, IReadOnlyDictionary<string, string[]>? exclusions = null)
    {
        var names = await Tables(connection, transaction);
        if (original != null && !names.SequenceEqual(original.Select(x => x.Name)))
            throw new MaintenanceFault("table_inventory_changed");
        var result = new List<TableSnapshot>();
        foreach (var table in names)
        {
            await using var shapeCommand = new NpgsqlCommand("""
                SELECT a.attname,format_type(a.atttypid,a.atttypmod),a.attnotnull,pg_get_expr(d.adbin,d.adrelid)
                FROM pg_attribute a JOIN pg_class c ON c.oid=a.attrelid
                JOIN pg_namespace n ON n.oid=c.relnamespace
                LEFT JOIN pg_attrdef d ON d.adrelid=a.attrelid AND d.adnum=a.attnum
                WHERE n.nspname='public' AND c.relname=@table AND a.attnum>0 AND NOT a.attisdropped
                ORDER BY a.attnum
                """, connection, transaction);
            shapeCommand.Parameters.AddWithValue("table", table);
            var columns = new List<ColumnShape>();
            await using (var reader = await shapeCommand.ExecuteReaderAsync())
                while (await reader.ReadAsync())
                    columns.Add(new(reader.GetString(0), reader.GetString(1), reader.GetBoolean(2), reader.IsDBNull(3) ? null : reader.GetString(3)));
            var previous = original?.Single(x => x.Name == table);
            if (previous != null && previous.Columns.Any(c => !columns.Contains(c)))
                throw new MaintenanceFault("original_column_changed");
            var projection = previous?.Columns ?? columns.ToArray();
            var excluded = exclusions?.GetValueOrDefault(table) ?? [];
            var id = table == "__EFMigrationsHistory" ? "MigrationId" : "Id";
            var where = excluded.Length == 0 ? "" : $" WHERE {Quote(id)}::text <> ALL(@excluded)";
            var query = $"SELECT row_to_json(q)::text FROM (SELECT {string.Join(",", projection.Select(c => Quote(c.Name)))} FROM public.{Quote(table)}{where}) q ORDER BY row_to_json(q)::text COLLATE \"C\"";
            await using var command = new NpgsqlCommand(query, connection, transaction) { CommandTimeout = 60 };
            if (excluded.Length != 0) command.Parameters.AddWithValue("excluded", excluded);
            using var digest = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
            long count = 0;
            await using (var reader = await command.ExecuteReaderAsync())
                while (await reader.ReadAsync())
                {
                    digest.AppendData(Encoding.UTF8.GetBytes(reader.GetString(0) + "\n"));
                    count++;
                }
            result.Add(new(table, projection, count, Convert.ToHexStringLower(digest.GetHashAndReset())));
        }
        return result.ToArray();
    }

    public static void AssertEqual(TableSnapshot[] before, TableSnapshot[] after)
    {
        if (before.Length != after.Length || before.Zip(after).Any(x =>
            x.First.Name != x.Second.Name || x.First.Rows != x.Second.Rows || x.First.Digest != x.Second.Digest
            || !x.First.Columns.SequenceEqual(x.Second.Columns)))
            throw new MaintenanceFault("data_preservation_failed");
    }
}
