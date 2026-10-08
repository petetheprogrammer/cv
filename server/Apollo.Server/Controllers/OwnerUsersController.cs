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
            RegisteredPcs = db.DeviceRegistrations.Count(x => x.AccountId == account.Id && x.RevokedAt == null)
        };

    private async Task Audit(Guid owner, string action, string subject)
    {
        db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = owner, Action = action,
            SubjectType = "account", SubjectId = subject, OccurredAt = clock.GetUtcNow() });
        await db.SaveChangesAsync(); // No search terms, emails, credentials or profile contents in audit data.
    }

    [HttpGet("/owner/users")]
    public async Task<IActionResult> Index(string? q, int page = 1)
    {
        var owner = await Owner();
        if (!ModelState.IsValid || q?.Length > 320 || page is < 1 or > 1_000_000) return BadRequest();
        q = q?.Trim() ?? "";
        var query = Rows(clock.GetUtcNow());
        if (q.Length > 0)
        {
            var normalized = q.ToUpperInvariant();
            var isId = Guid.TryParse(q, out var id);
            query = query.Where(x => (x.Email != null && x.Email.ToUpper().Contains(normalized)) || (isId && x.Id == id));
        }
        var total = await query.CountAsync();
        var users = await query.OrderByDescending(x => x.CreatedAt).ThenBy(x => x.Id)
            .Skip((page - 1) * PageSize).Take(PageSize).ToListAsync();
        await Audit(owner, "users.list", page.ToString(System.Globalization.CultureInfo.InvariantCulture));
        return View(new OwnerUserList(q, page, PageSize, total, users));
    }

    [HttpGet("/owner/users/{id:guid}")]
    public async Task<IActionResult> Details(Guid id)
    {
        var owner = await Owner();
        var now = clock.GetUtcNow();
        var user = await Rows(now).SingleOrDefaultAsync(x => x.Id == id);
        if (user == null) return NotFound();
        var profile = await db.Accounts.Where(x => x.Id == id)
            .Select(x => new { x.DiagnosticsAcceptedAt, x.DiagnosticsPolicyVersion }).SingleAsync();
        var lockedUntil = await db.Users.Where(x => x.Id == id && x.LockoutEnabled)
            .Select(x => x.LockoutEnd).SingleOrDefaultAsync();
        var licenses = await db.Entitlements.AsNoTracking().Where(x => x.AccountId == id)
            .OrderByDescending(x => x.StartsAt).ThenBy(x => x.Id).Take(50)
            .Select(x => new OwnerUserLicense { Product = x.Product.DisplayName, ProductEnabled = x.Product.IsActive,
                Source = x.Source, StartsAt = x.StartsAt, ExpiresAt = x.ExpiresAt, RevokedAt = x.RevokedAt }).ToListAsync();
        var devices = await db.DeviceRegistrations.AsNoTracking().Where(x => x.AccountId == id)
            .OrderByDescending(x => x.LastSeenAt).ThenBy(x => x.Id).Take(50)
            .Select(x => new OwnerUserDevice(x.Id, x.DisplayName, x.KeyThumbprint, x.Protection, x.LastSeenAt, x.RevokedAt,
                db.DeviceAssignments.Any(a => a.AccountId == id && a.DeviceRegistrationId == x.Id))).ToListAsync();
        var tickets = await db.SupportTickets.AsNoTracking().Where(x => x.AccountId == id)
            .OrderByDescending(x => x.CreatedAt).ThenBy(x => x.Id).Take(50)
            .Select(x => new OwnerUserTicket(x.Id, x.Subject, x.CreatedAt)).ToListAsync();
        var discord = await db.DiscordLinks.Where(x => x.AccountId == id && x.DisconnectRequestedAt == null)
            .Select(x => x.DiscordUserId).SingleOrDefaultAsync();
        await Audit(owner, "users.read", id.ToString());
        return View(new OwnerUserDetails(user,
            profile.DiagnosticsAcceptedAt != null && profile.DiagnosticsPolicyVersion == ProfilePolicy.Version,
            profile.DiagnosticsAcceptedAt, lockedUntil > now ? lockedUntil : null, now, licenses, devices, tickets, discord));
    }
}
