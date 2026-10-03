using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Design;

namespace Apollo.Server.Data;

public sealed class DesignTimeFactory : IDesignTimeDbContextFactory<ApolloDbContext>
{
    public ApolloDbContext CreateDbContext(string[] args) => new(new DbContextOptionsBuilder<ApolloDbContext>()
        .UseNpgsql(Environment.GetEnvironmentVariable("APOLLO_MIGRATION_CONNECTION") ?? "Host=127.0.0.1;Port=1;Database=apollo_design_only;Username=unused")
        .UseOpenIddict().Options);
}
