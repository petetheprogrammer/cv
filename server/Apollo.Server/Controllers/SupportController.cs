using System.Security.Claims;
using Apollo.Server.Data;
using Apollo.Server.Diagnostics;
using Apollo.Server.Models;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Controllers;

[Authorize]
[EnableRateLimiting("browser")]
public sealed class SupportController(ApolloDbContext db, SupportService support, TimeProvider clock, PublicHosting hosting) : Controller
{
    private async Task<Account> Current(bool owner = false)
    {
        if (!Guid.TryParse(User.FindFirstValue(ClaimTypes.NameIdentifier), out var id)) throw new ApiFault(401, "sign_in_required");
        var account = await db.Accounts.SingleOrDefaultAsync(x => x.Id == id && x.DisabledAt == null);
        if (account is null || owner && account.Role != AccountRole.Owner) throw new ApiFault(403, "owner_required");
        if (owner && PublicHosting.IsIngress(HttpContext)) throw new ApiFault(404, "not_found");
        if (owner && hosting.RequireOwnerMfa && (!User.HasClaim("amr", "mfa") || !await db.Users.AnyAsync(x => x.Id == id && x.TwoFactorEnabled)))
            throw new ApiFault(403, "owner_mfa_required");
        return account;
    }

    [HttpGet("/support")]
    public async Task<IActionResult> Index()
    {
        var account = await Current();
        ViewData["Sharing"] = ProfilePolicy.Accepted(account);
        ViewData["Owner"] = account.Role == AccountRole.Owner;
        ViewData["Devices"] = await db.DeviceRegistrations.Where(x => x.AccountId == account.Id && x.RevokedAt == null).ToListAsync();
        return View(await db.SupportTickets.Where(x => x.AccountId == account.Id).OrderByDescending(x => x.CreatedAt).Take(100).ToListAsync());
    }

    [HttpPost("/support/tickets"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Create(string subject, string message)
    {
        var account = await Current();
        await using var tx = await db.Database.BeginTransactionAsync();
        await db.Accounts.FromSqlInterpolated($"SELECT * FROM \"Accounts\" WHERE \"Id\" = {account.Id} FOR UPDATE").SingleAsync();
        var ticket = await support.CreateTicket(account.Id, new TicketRequest(subject, message));
        await db.SaveChangesAsync(); await tx.CommitAsync();
        return Redirect($"/support/tickets/{ticket.Id}");
    }

    [HttpGet("/support/tickets/{id:guid}")]
    public async Task<IActionResult> Details(Guid id)
    {
        var account = await Current();
        if (account.Role == AccountRole.Owner) await Current(true);
        var ticket = await db.SupportTickets.SingleOrDefaultAsync(x => x.Id == id && (x.AccountId == account.Id || account.Role == AccountRole.Owner && !PublicHosting.IsIngress(HttpContext)));
        if (ticket is null) return NotFound();
        if (account.Role == AccountRole.Owner)
        {
            db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = account.Id, Action = "support.read", SubjectType = "ticket", SubjectId = id.ToString(), OccurredAt = clock.GetUtcNow() });
            await db.SaveChangesAsync();
        }
        var report = await db.DiagnosticReports.SingleOrDefaultAsync(x => x.Id == ticket.ReportId && x.AccountId == ticket.AccountId && x.DeleteAfter > clock.GetUtcNow());
        ViewData["Report"] = report;
        return View(ticket);
    }

    [HttpPost("/support/sharing"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Sharing(bool enabled, string? policyVersion = null)
    {
        if (enabled && policyVersion != ProfilePolicy.Version) return BadRequest("Accept the current disclosed technical-profile policy explicitly.");
        var current = await Current();
        await using var tx = await db.Database.BeginTransactionAsync();
        var account = await db.Accounts.FromSqlInterpolated($"SELECT * FROM \"Accounts\" WHERE \"Id\" = {current.Id} FOR UPDATE").SingleAsync();
        account.DiagnosticsAcceptedAt = enabled ? clock.GetUtcNow() : null;
        if (enabled) account.DiagnosticsPolicyVersion = ProfilePolicy.Version;
        if (!enabled) await db.DiagnosticReports.Where(x => x.AccountId == account.Id).ExecuteDeleteAsync();
        if (!enabled) await ActivityService.Delete(db, account.Id);
        db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = account.Id, Action = enabled ? "sharing.accept" : "sharing.revoke_delete", SubjectType = "account", SubjectId = account.Id.ToString(), OccurredAt = clock.GetUtcNow() });
        await db.SaveChangesAsync(); await tx.CommitAsync();
        return Redirect("/support");
    }

    [HttpGet("/owner")]
    public async Task<IActionResult> Owner(string? gpu, string? driver, string? windowsBuild, string? apolloVersion, string? script, string? q = null, bool history = false)
    {
        var owner = await Current(true);
        var query = db.DiagnosticReports.Where(x => x.DeleteAfter > clock.GetUtcNow());
        if (!history) query = query.Where(x => x.Id == db.DiagnosticReports
            .Where(y => y.AccountId == x.AccountId && y.DeviceId == x.DeviceId && y.DeleteAfter > clock.GetUtcNow())
            .OrderByDescending(y => y.CollectedAt).ThenByDescending(y => y.ReceivedAt).ThenByDescending(y => y.Id)
            .Select(y => y.Id).First());
        q = (q ?? "").Trim();
        if (q.Length > 320) return BadRequest("Search is too long.");
        if (q.Length > 0) query = query.Where(x => db.Accounts.Any(a => a.Id == x.AccountId && a.Email != null && a.Email.ToLower().Contains(q.ToLower())));
        if (!string.IsNullOrWhiteSpace(gpu)) query = query.Where(x => x.Gpu.Contains(gpu));
        if (!string.IsNullOrWhiteSpace(driver)) query = query.Where(x => x.Driver.Contains(driver));
        if (!string.IsNullOrWhiteSpace(windowsBuild)) query = query.Where(x => x.WindowsBuild.Contains(windowsBuild));
        if (!string.IsNullOrWhiteSpace(apolloVersion)) query = query.Where(x => x.ApolloVersion == apolloVersion);
        if (!string.IsNullOrWhiteSpace(script)) query = query.Where(x => x.Script == script);
        db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = owner.Id, Action = "support.search", SubjectType = "reports", SubjectId = "filtered", OccurredAt = clock.GetUtcNow() });
        await db.SaveChangesAsync();
        var rows = await query.OrderByDescending(x => x.CollectedAt).ThenByDescending(x => x.Id).Take(100).ToListAsync();
        var tickets = await db.SupportTickets.OrderByDescending(x => x.CreatedAt).Take(100).ToListAsync();
        var accountIds = rows.Select(x => x.AccountId).Concat(tickets.Select(x => x.AccountId)).Distinct().ToArray();
        var emails = await db.Accounts.Where(x => accountIds.Contains(x.Id)).Select(x => new { x.Id, x.Email }).ToDictionaryAsync(x => x.Id, x => x.Email ?? "No email recorded");
        var deviceIds = rows.Select(x => x.DeviceId).Distinct().ToArray();
        var devices = await db.DeviceRegistrations.Where(x => deviceIds.Contains(x.Id)).Select(x => new { x.Id, x.AccountId, x.DisplayName, x.KeyThumbprint }).ToDictionaryAsync(x => x.Id);
        var reports = rows.Select(x => {
            var device = devices.GetValueOrDefault(x.DeviceId);
            if (device?.AccountId != x.AccountId) device = null;
            return new OwnerReportRow(x.Id, x.AccountId, x.DeviceId, emails.GetValueOrDefault(x.AccountId, "No email recorded"),
                device?.DisplayName ?? "Previously registered PC", device?.KeyThumbprint ?? "Unavailable", x.ObservedIp,
                x.CollectedAt, x.Gpu, x.Driver, x.WindowsBuild, x.ApolloVersion, x.Script);
        }).ToList();
        return View(new OwnerReports(q, gpu ?? "", driver ?? "", windowsBuild ?? "", apolloVersion ?? "", script ?? "", history,
            await db.Accounts.CountAsync(), reports, tickets.Select(x => new OwnerReportTicket(x.Id, x.AccountId,
                emails.GetValueOrDefault(x.AccountId, "No email recorded"), x.Subject, x.CreatedAt)).ToList()));
    }

    [HttpPost("/owner/grants"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Grant(string email, int days, string packageSha256, string version, string productKey = "auto-swing")
    {
        var owner = await Current(true);
        if (days is < 1 or > 31 || !DeviceProof.IsDigest(packageSha256) || version is not { Length: > 0 and <= 50 }
            || string.IsNullOrEmpty(productKey) || !Apollo.Server.Licensing.PaidProducts.All.ContainsKey(productKey)) return BadRequest();
        var customer = await db.Accounts.SingleOrDefaultAsync(x => x.Email == email);
        if (customer is null) return NotFound();
        await using var tx = await db.Database.BeginTransactionAsync();
        await db.Accounts.FromSqlInterpolated($"SELECT * FROM \"Accounts\" WHERE \"Id\" = {customer.Id} FOR UPDATE").SingleAsync();
        var product = await db.Products.SingleOrDefaultAsync(x => x.Key == productKey && x.IsActive);
        if (product is null) return NotFound();
        var release = await db.ResourceReleases.SingleOrDefaultAsync(x => x.ProductId == product.Id && x.Version == version);
        if (release is not null && release.Sha256 != packageSha256) return Conflict("A published version is immutable.");
        if (release is null) db.ResourceReleases.Add(new ResourceRelease { ProductId = product.Id, Version = version, Channel = ReleaseChannel.Beta,
            Sha256 = packageSha256, ObjectKey = $"test/{productKey}/{version}", PublishedAt = clock.GetUtcNow() });
        db.Entitlements.Add(new Entitlement { AccountId = customer.Id, ProductId = product.Id, Source = EntitlementSource.OwnerGrant, StartsAt = clock.GetUtcNow(), ExpiresAt = clock.GetUtcNow().AddDays(days) });
        db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = owner.Id, Action = "entitlement.grant", SubjectType = "account", SubjectId = customer.Id.ToString(), OccurredAt = clock.GetUtcNow() });
        await db.SaveChangesAsync(); await tx.CommitAsync();
        return Redirect("/owner");
    }

    [HttpPost("/owner/revoke"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Revoke(string email, string productKey = "auto-swing")
    {
        var owner = await Current(true);
        if (string.IsNullOrEmpty(productKey) || !Apollo.Server.Licensing.PaidProducts.All.ContainsKey(productKey)) return BadRequest();
        var customer = await db.Accounts.SingleOrDefaultAsync(x => x.Email == email);
        if (customer is null) return NotFound();
        await using var tx = await db.Database.BeginTransactionAsync();
        await db.Accounts.FromSqlInterpolated($"SELECT * FROM \"Accounts\" WHERE \"Id\" = {customer.Id} FOR UPDATE").SingleAsync();
        await db.Entitlements.Where(x => x.AccountId == customer.Id && x.Product.Key == productKey && x.RevokedAt == null)
            .ExecuteUpdateAsync(update => update.SetProperty(x => x.RevokedAt, clock.GetUtcNow()));
        db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = owner.Id, Action = "entitlement.revoke", SubjectType = "account", SubjectId = customer.Id.ToString(), OccurredAt = clock.GetUtcNow() });
        await db.SaveChangesAsync(); await tx.CommitAsync();
        return Redirect("/owner");
    }
}
