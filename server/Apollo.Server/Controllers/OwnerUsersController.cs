using System.Security.Claims;
using Apollo.Server.Data;
using Apollo.Server.Diagnostics;
using Apollo.Server.Models;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Controllers;

[Authorize, EnableRateLimiting("browser")]
public sealed class OwnerUsersController(ApolloDbContext db, TimeProvider clock, PublicHosting hosting) : Controller
{
    private const int PageSize = 50;
    private const int DevicesPerAccount = 50;
    [HttpGet("/owner/sign-in-checks")]
    public async Task<IActionResult> SignInChecks([FromServices] NativeSignInChecks checks)
    {
        var owner = await Owner();
        await Audit(owner, "signin.checks.read", "recent-statuses");
        return View("SignInChecks", checks.Snapshot());
    }
    private async Task<Guid> Owner()
    {
        if (!Guid.TryParse(User.FindFirstValue(ClaimTypes.NameIdentifier), out var id)) throw new ApiFault(401, "sign_in_required");
        if (!await db.Accounts.AnyAsync(x => x.Id == id && x.DisabledAt == null && x.Role == AccountRole.Owner))
            throw new ApiFault(403, "owner_required");
        if (PublicHosting.IsIngress(HttpContext)) throw new ApiFault(404, "not_found");
        if (hosting.RequireOwnerMfa && (!User.HasClaim("amr", "mfa") || !await db.Users.AnyAsync(x => x.Id == id && x.TwoFactorEnabled)))
            throw new ApiFault(403, "owner_mfa_required");
        return id;
    }

    private IQueryable<OwnerUserRow> Rows(DateTimeOffset now) =>
        from account in db.Accounts.AsNoTracking()
        join identity in db.Users.AsNoTracking() on account.Id equals identity.Id into identities
        from identity in identities.DefaultIfEmpty()
        select new OwnerUserRow
        {
            Id = account.Id, Email = identity != null ? identity.Email ?? account.Email : account.Email,
            Role = account.Role, CreatedAt = account.CreatedAt, DisabledAt = account.DisabledAt,
            HasLogin = identity != null, EmailConfirmed = identity != null && identity.EmailConfirmed,
            TwoFactorEnabled = identity != null && identity.TwoFactorEnabled,
            ActiveLicenses = db.Entitlements.Count(x => x.AccountId == account.Id && account.DisabledAt == null &&
                x.Product.IsActive && x.RevokedAt == null && x.StartsAt <= now && (x.ExpiresAt == null || x.ExpiresAt > now)),
            RegisteredPcs = db.DeviceRegistrations.Count(x => x.AccountId == account.Id && x.RevokedAt == null),
            SwingTriggers = db.SwingActivities.Where(x => x.AccountId == account.Id).Sum(x => (long?)x.Total) ?? 0,
            LastSwingReport = db.SwingActivities.Where(x => x.AccountId == account.Id).Max(x => (DateTimeOffset?)x.UpdatedAt)
        };

    private IOrderedQueryable<DiagnosticReport> RetainedReports(DateTimeOffset now) =>
        db.DiagnosticReports.Where(report => report.DeleteAfter > now)
            .OrderByDescending(report => report.ReceivedAt).ThenByDescending(report => report.Id);

    private IQueryable<OwnerUserDevice> Devices(Guid accountId, DateTimeOffset now)
    {
        var reports = RetainedReports(now).Where(r => r.AccountId == accountId);
        return db.DeviceRegistrations.AsNoTracking().Where(x => x.AccountId == accountId)
            .OrderByDescending(x => x.LastSeenAt).ThenBy(x => x.Id).Take(DevicesPerAccount)
            .Select(x => new OwnerUserDevice(x.Id, x.DisplayName, x.KeyThumbprint, x.Protection, x.LastSeenAt, x.RevokedAt,
                db.DeviceAssignments.Any(a => a.AccountId == accountId && a.DeviceRegistrationId == x.Id),
                x.ApolloVersion ?? reports.Where(r => r.DeviceId == x.Id).Select(r => r.ApolloVersion).FirstOrDefault(),
                x.VersionReportedAt ?? reports.Where(r => r.DeviceId == x.Id).Select(r => (DateTimeOffset?)r.ReceivedAt).FirstOrDefault(),
                db.SwingActivities.Where(a => a.AccountId == accountId && a.DeviceId == x.Id).Sum(a => (long?)a.Total) ?? 0));
    }

    private async Task LoadDeviceSummaries(IReadOnlyList<OwnerUserRow> users, DateTimeOffset now)
    {
        if (users.Count == 0) return;
        var accountIds = users.Select(user => user.Id).ToArray();
        var reports = RetainedReports(now);
        // Rank within each account in PostgreSQL. Only fetch fields displayed
        // in the directory, leaving assignment and activity details to Details.
        var byAccount = await db.DeviceRegistrations.AsNoTracking()
            .Where(device => accountIds.Contains(device.AccountId))
            .GroupBy(device => device.AccountId)
            .Select(group => new
            {
                AccountId = group.Key,
                Devices = group.OrderByDescending(device => device.LastSeenAt).ThenBy(device => device.Id)
                    .Take(DevicesPerAccount)
                    .Select(device => new OwnerDeviceSummary(device.DisplayName, device.RevokedAt,
                        device.ApolloVersion ?? reports
                            .Where(r => r.AccountId == device.AccountId && r.DeviceId == device.Id)
                            .Select(r => r.ApolloVersion).FirstOrDefault(),
                        device.VersionReportedAt ?? reports
                            .Where(r => r.AccountId == device.AccountId && r.DeviceId == device.Id)
                            .Select(r => (DateTimeOffset?)r.ReceivedAt).FirstOrDefault()))
                    .ToList()
            })
            .ToDictionaryAsync(group => group.AccountId, group => group.Devices);
        foreach (var user in users)
            if (byAccount.TryGetValue(user.Id, out var devices)) user.Devices = devices;
    }

    private async Task Audit(Guid owner, string action, string subject)
    {
        db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = owner, Action = action,
            SubjectType = "account", SubjectId = subject, OccurredAt = clock.GetUtcNow() });
        await db.SaveChangesAsync(); // No search terms, emails, credentials or profile contents in audit data.
    }

    [HttpGet("/owner/users")]
    public async Task<IActionResult> Index(string? q, int page = 1, string? apolloVersion = null)
    {
        var owner = await Owner();
        if (!ModelState.IsValid || q?.Length > 320 || apolloVersion?.Length > 64 || page is < 1 or > 1_000_000) return BadRequest();
        q = q?.Trim() ?? "";
        apolloVersion = apolloVersion?.Trim() ?? "";
        var now = clock.GetUtcNow();
        var query = Rows(now);
        if (apolloVersion.Length > 0)
        {
            var reports = RetainedReports(now);
            query = query.Where(a => db.DeviceRegistrations.Any(d => d.AccountId == a.Id &&
                (d.ApolloVersion ?? reports.Where(r => r.AccountId == a.Id && r.DeviceId == d.Id)
                    .Select(r => r.ApolloVersion).FirstOrDefault()) == apolloVersion));
        }
        if (q.Length > 0)
        {
            var normalized = q.ToUpperInvariant();
            var isId = Guid.TryParse(q, out var id);
            query = query.Where(x => (x.Email != null && x.Email.ToUpper().Contains(normalized)) || (isId && x.Id == id));
        }
        var total = await query.CountAsync();
        var users = await query.OrderByDescending(x => x.CreatedAt).ThenBy(x => x.Id)
            .Skip((page - 1) * PageSize).Take(PageSize).ToListAsync();
        await LoadDeviceSummaries(users, now);
        await Audit(owner, "users.list", page.ToString(System.Globalization.CultureInfo.InvariantCulture));
        return View(new OwnerUserList(q, page, PageSize, total, users, apolloVersion));
    }

    [HttpGet("/owner/users/{id:guid}")]
    public async Task<IActionResult> Details(Guid id)
    {
        var owner = await Owner();
        var now = clock.GetUtcNow();
        var user = await Rows(now).SingleOrDefaultAsync(x => x.Id == id);
        if (user == null) return NotFound();
        var profile = await db.Accounts.Where(x => x.Id == id).Select(account => new
        {
            account.DiagnosticsAcceptedAt, account.DiagnosticsPolicyVersion,
            LockedUntil = db.Users.Where(x => x.Id == account.Id && x.LockoutEnabled)
                .Select(x => x.LockoutEnd).SingleOrDefault(),
            Discord = db.DiscordLinks.Where(x => x.AccountId == account.Id && x.DisconnectRequestedAt == null)
                .Select(x => x.DiscordUserId).SingleOrDefault()
        }).SingleAsync();
        var licenses = await db.Entitlements.AsNoTracking().Where(x => x.AccountId == id)
            .OrderByDescending(x => x.StartsAt).ThenBy(x => x.Id).Take(50)
            .Select(x => new OwnerUserLicense { Product = x.Product.DisplayName, ProductEnabled = x.Product.IsActive,
                Source = x.Source, StartsAt = x.StartsAt, ExpiresAt = x.ExpiresAt, RevokedAt = x.RevokedAt }).ToListAsync();
        var devices = await Devices(id, now).ToListAsync();
        var tickets = await db.SupportTickets.AsNoTracking().Where(x => x.AccountId == id)
            .OrderByDescending(x => x.CreatedAt).ThenBy(x => x.Id).Take(50)
            .Select(x => new OwnerUserTicket(x.Id, x.Subject, x.CreatedAt)).ToListAsync();
        await Audit(owner, "users.read", id.ToString());
        return View(new OwnerUserDetails(user,
            profile.DiagnosticsAcceptedAt != null && profile.DiagnosticsPolicyVersion == ProfilePolicy.Version,
            profile.DiagnosticsAcceptedAt, profile.LockedUntil > now ? profile.LockedUntil : null, now,
            licenses, devices, tickets, profile.Discord));
    }
}
