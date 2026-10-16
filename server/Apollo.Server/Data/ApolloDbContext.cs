using Microsoft.EntityFrameworkCore;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.Identity.EntityFrameworkCore;

namespace Apollo.Server.Data;

public sealed class ApolloDbContext(DbContextOptions<ApolloDbContext> options) : IdentityDbContext<AuthUser, IdentityRole<Guid>, Guid>(options)
{
    public DbSet<RedemptionKey> RedemptionKeys => Set<RedemptionKey>();
    public DbSet<Apollo.Server.Security.AccountMailEntry> AccountMailEntries => Set<Apollo.Server.Security.AccountMailEntry>();
    public DbSet<DiscordLink> DiscordLinks => Set<DiscordLink>();
    public DbSet<DiscordLinkAttempt> DiscordLinkAttempts => Set<DiscordLinkAttempt>();
    public DbSet<DeviceChallenge> DeviceChallenges => Set<DeviceChallenge>();
    public DbSet<DiagnosticReport> DiagnosticReports => Set<DiagnosticReport>();
    public DbSet<Apollo.Server.Diagnostics.SwingActivity> SwingActivities => Set<Apollo.Server.Diagnostics.SwingActivity>();
    public DbSet<SupportTicket> SupportTickets => Set<SupportTicket>();
    public DbSet<Account> Accounts => Set<Account>();
    public DbSet<Product> Products => Set<Product>();
    public DbSet<BillingPrice> BillingPrices => Set<BillingPrice>();
    public DbSet<Subscription> Subscriptions => Set<Subscription>();
    public DbSet<Entitlement> Entitlements => Set<Entitlement>();
    public DbSet<DeviceRegistration> DeviceRegistrations => Set<DeviceRegistration>();
    public DbSet<DeviceAssignment> DeviceAssignments => Set<DeviceAssignment>();
    public DbSet<RunLease> RunLeases => Set<RunLease>();
    public DbSet<ResourceRelease> ResourceReleases => Set<ResourceRelease>();
    public DbSet<Apollo.Server.Licensing.ProtectedModel> ProtectedModels => Set<Apollo.Server.Licensing.ProtectedModel>();
    public DbSet<ProcessedBillingEvent> ProcessedBillingEvents => Set<ProcessedBillingEvent>();
    public DbSet<AdminAuditEvent> AdminAuditEvents => Set<AdminAuditEvent>();

    protected override void OnModelCreating(ModelBuilder modelBuilder)
    {
        base.OnModelCreating(modelBuilder);
        modelBuilder.UseOpenIddict();
        modelBuilder.Entity<Apollo.Server.Security.AccountMailEntry>(entity =>
        {
            entity.HasIndex(x => x.CreatedAt);
            entity.HasIndex(x => new { x.AccountId, x.CreatedAt });
            entity.Property(x => x.Kind).HasMaxLength(16);
            entity.HasOne<Account>().WithMany().HasForeignKey(x => x.AccountId).OnDelete(DeleteBehavior.Restrict);
        });
        modelBuilder.Entity<RedemptionKey>(entity =>
        {
            entity.HasIndex(x => x.Digest).IsUnique();
            entity.HasOne<Account>().WithMany().HasForeignKey(x => x.RedeemedBy).OnDelete(DeleteBehavior.Restrict);
            entity.HasOne<Entitlement>().WithMany().HasForeignKey(x => x.EntitlementId).OnDelete(DeleteBehavior.Restrict);
            entity.ToTable(t => t.HasCheckConstraint("CK_RedemptionKeys_Days", "\"Days\" BETWEEN 1 AND 366"));
        });
        modelBuilder.Entity<DiscordLink>(entity =>
        {
            entity.HasKey(x => x.AccountId);
            entity.HasIndex(x => x.DiscordUserId).IsUnique();
            entity.HasIndex(x => x.NextAttemptAt);
            entity.HasOne<Account>().WithOne().HasForeignKey<DiscordLink>(x => x.AccountId).OnDelete(DeleteBehavior.Restrict);
            entity.Property(x => x.DiscordUserId).HasMaxLength(20);
            entity.Property(x => x.GuildId).HasMaxLength(20);
            entity.Property(x => x.RoleId).HasMaxLength(20);
            entity.Property(x => x.Status).HasMaxLength(40);
        });
        modelBuilder.Entity<DiscordLinkAttempt>(entity =>
        {
            entity.HasKey(x => x.AccountId);
            entity.HasOne<Account>().WithOne().HasForeignKey<DiscordLinkAttempt>(x => x.AccountId).OnDelete(DeleteBehavior.Restrict);
            entity.Property(x => x.NonceDigest).HasMaxLength(64);
        });
        modelBuilder.Entity<DeviceChallenge>().HasIndex(x => x.ExpiresAt);
        modelBuilder.Entity<Apollo.Server.Diagnostics.SwingActivity>(entity =>
        {
            entity.HasIndex(x => new { x.AccountId, x.StartedAt });
            entity.HasIndex(x => x.DeviceId);
            entity.HasOne<Account>().WithMany().HasForeignKey(x => x.AccountId).OnDelete(DeleteBehavior.Restrict);
            entity.HasOne<DeviceRegistration>().WithMany().HasForeignKey(x => x.DeviceId).OnDelete(DeleteBehavior.Restrict);
            entity.ToTable(t => t.HasCheckConstraint("CK_SwingActivities_Total", "\"Total\" BETWEEN 0 AND 1000000"));
        });
        modelBuilder.Entity<DiagnosticReport>(entity =>
        {
            entity.HasIndex(x => new { x.AccountId, x.CollectedAt });
            entity.HasIndex(x => x.DeleteAfter);
            entity.HasOne<Account>().WithMany().HasForeignKey(x => x.AccountId).OnDelete(DeleteBehavior.Restrict);
            entity.Property(x => x.ProfileJson).HasColumnType("jsonb");
        });
        modelBuilder.Entity<SupportTicket>(entity =>
        {
            entity.HasIndex(x => new { x.AccountId, x.CreatedAt });
            entity.HasOne<Account>().WithMany().HasForeignKey(x => x.AccountId).OnDelete(DeleteBehavior.Restrict);
            entity.HasOne<DiagnosticReport>().WithMany().HasForeignKey(x => x.ReportId).OnDelete(DeleteBehavior.SetNull);
        });
        modelBuilder.Entity<Account>(entity =>
        {
            entity.HasIndex(value => value.Subject).IsUnique();
            entity.Property(value => value.Subject).HasMaxLength(200);
            entity.Property(value => value.Email).HasMaxLength(320);
            entity.Property(value => value.Role).HasConversion<string>().HasMaxLength(20);
        });

        modelBuilder.Entity<Product>(entity =>
        {
            entity.HasIndex(value => value.Key).IsUnique();
            entity.Property(value => value.Key).HasMaxLength(100);
            entity.Property(value => value.DisplayName).HasMaxLength(200);
            entity.Property(value => value.Description).HasMaxLength(4_000);
        });

        modelBuilder.Entity<BillingPrice>(entity =>
        {
            entity.HasIndex(value => new { value.Provider, value.ProviderPriceId }).IsUnique();
            entity.Property(value => value.Provider).HasMaxLength(50);
            entity.Property(value => value.ProviderPriceId).HasMaxLength(200);
            entity.Property(value => value.Currency).HasMaxLength(3).IsFixedLength();
            entity.Property(value => value.BillingInterval).HasMaxLength(20);
            entity.ToTable(table => table.HasCheckConstraint(
                "CK_BillingPrices_UnitAmountMinor", "\"UnitAmountMinor\" >= 0"));
        });

        modelBuilder.Entity<Subscription>(entity =>
        {
            entity.HasIndex(value => new { value.Provider, value.ProviderSubscriptionId }).IsUnique();
            entity.Property(value => value.Provider).HasMaxLength(50);
            entity.Property(value => value.ProviderSubscriptionId).HasMaxLength(200);
            entity.Property(value => value.State).HasConversion<string>().HasMaxLength(30);
        });

        modelBuilder.Entity<Entitlement>(entity =>
        {
            entity.HasIndex(value => new { value.AccountId, value.ProductId });
            entity.Property(value => value.Source).HasConversion<string>().HasMaxLength(30);
            entity.ToTable(table => table.HasCheckConstraint(
                "CK_Entitlements_TimeRange",
                "\"ExpiresAt\" IS NULL OR \"ExpiresAt\" > \"StartsAt\""));
        });

        modelBuilder.Entity<DeviceRegistration>(entity =>
        {
            entity.Property(value => value.ApolloVersion).HasMaxLength(64);
            entity.HasIndex(value => new { value.AccountId, value.KeyThumbprint }).IsUnique();
            entity.Property(value => value.KeyThumbprint).HasMaxLength(64);
            entity.Property(value => value.DisplayName).HasMaxLength(200);
        });

        modelBuilder.Entity<DeviceAssignment>(entity =>
        {
            entity.HasKey(value => value.AccountId);
            entity.HasIndex(value => value.DeviceRegistrationId).IsUnique();
            entity.HasOne(value => value.Account)
                .WithOne()
                .HasForeignKey<DeviceAssignment>(value => value.AccountId)
                .OnDelete(DeleteBehavior.Restrict);
            entity.HasOne(value => value.DeviceRegistration)
                .WithOne()
                .HasForeignKey<DeviceAssignment>(value => value.DeviceRegistrationId)
                .OnDelete(DeleteBehavior.Restrict);
            entity.ToTable(table => table.HasCheckConstraint(
                "CK_DeviceAssignments_Generation", "\"Generation\" > 0"));
        });

        modelBuilder.Entity<RunLease>(entity =>
        {
            entity.HasIndex(value => value.TokenDigest).IsUnique();
            entity.HasIndex(value => new { value.AccountId, value.ExpiresAt });
            entity.Property(value => value.TokenDigest).HasMaxLength(64);
            entity.ToTable(table => table.HasCheckConstraint(
                "CK_RunLeases_TimeRange", "\"ExpiresAt\" > \"IssuedAt\""));
        });

        modelBuilder.Entity<ResourceRelease>(entity =>
        {
            entity.HasIndex(value => new { value.ProductId, value.Version }).IsUnique();
            entity.HasIndex(value => value.ObjectKey).IsUnique();
            entity.Property(value => value.Version).HasMaxLength(50);
            entity.Property(value => value.Channel).HasConversion<string>().HasMaxLength(20);
            entity.Property(value => value.ObjectKey).HasMaxLength(500);
            entity.Property(value => value.Sha256).HasMaxLength(64);
            entity.ToTable(table => table.HasCheckConstraint(
                "CK_ResourceReleases_SizeBytes", "\"SizeBytes\" >= 0"));
        });

        modelBuilder.Entity<Apollo.Server.Licensing.ProtectedModel>(entity =>
        {
            entity.Property(x=>x.ContainerSha256).HasMaxLength(64);
            entity.Property(x=>x.ManifestHashesJson).HasMaxLength(8192);
            entity.Property(x=>x.ProtectedKey).HasMaxLength(4096);
            entity.HasIndex(x=>new{x.ProductId,x.ContainerSha256}).IsUnique();
        });

        modelBuilder.Entity<ProcessedBillingEvent>(entity =>
        {
            entity.HasIndex(value => new { value.Provider, value.ProviderEventId }).IsUnique();
            entity.Property(value => value.Provider).HasMaxLength(50);
            entity.Property(value => value.ProviderEventId).HasMaxLength(200);
            entity.Property(value => value.PayloadSha256).HasMaxLength(64);
        });

        modelBuilder.Entity<AdminAuditEvent>(entity =>
        {
            entity.Property(value => value.Id).UseIdentityByDefaultColumn();
            entity.HasIndex(value => value.OccurredAt);
            entity.Property(value => value.Action).HasMaxLength(100);
            entity.Property(value => value.SubjectType).HasMaxLength(100);
            entity.Property(value => value.SubjectId).HasMaxLength(200);
            entity.Property(value => value.DataJson).HasColumnType("jsonb");
            entity.HasOne(value => value.ActorAccount)
                .WithMany()
                .HasForeignKey(value => value.ActorAccountId)
                .OnDelete(DeleteBehavior.SetNull);
        });

        foreach (var foreignKey in modelBuilder.Model.GetEntityTypes().SelectMany(type => type.GetForeignKeys()))
        {
            if (foreignKey.DeleteBehavior == DeleteBehavior.Cascade && !foreignKey.IsOwnership)
            {
                foreignKey.DeleteBehavior = DeleteBehavior.Restrict;
            }
        }
    }
}
