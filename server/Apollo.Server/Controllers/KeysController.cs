using System.Security.Claims;
using Apollo.Server.Data;
using Apollo.Server.Licensing;
using Apollo.Server.Models;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Controllers;

[Authorize, EnableRateLimiting("browser")]
public sealed class KeysController(ApolloDbContext db, RedemptionService keys, PublicHosting hosting, TimeProvider clock) : Controller
{
    private async Task<Account> Current(bool owner = false)
    {
        if (!Guid.TryParse(User.FindFirstValue(ClaimTypes.NameIdentifier), out var id)) throw new ApiFault(401, "sign_in_required");
        var account = await db.Accounts.SingleOrDefaultAsync(x => x.Id == id && x.DisabledAt == null);
        if (account == null || owner && account.Role != AccountRole.Owner) throw new ApiFault(403, "owner_required");
        if (owner && PublicHosting.IsIngress(HttpContext)) throw new ApiFault(404, "not_found");
        if (owner && hosting.RequireOwnerMfa && (!User.HasClaim("amr", "mfa") || !await db.Users.AnyAsync(x => x.Id == id && x.TwoFactorEnabled)))
            throw new ApiFault(403, "owner_mfa_required");
        return account;
    }
    [HttpGet("/owner/keys")]
    public async Task<IActionResult> OwnerKeys()
    {
        await Current(true);
        var products = await db.Products.Where(x => x.IsActive).OrderBy(x => x.DisplayName)
            .Select(x => new OwnerKeyProduct(x.Key, x.DisplayName)).ToListAsync();
        var rows = await Rows().OrderByDescending(x => x.CreatedAt).ThenBy(x => x.Id).Take(100).ToListAsync();
        return View(new OwnerKeyList(rows, products, clock.GetUtcNow()));
    }

    private IQueryable<OwnerKeyRow> Rows() =>
        from key in db.RedemptionKeys.AsNoTracking()
        join account in db.Accounts on key.RedeemedBy equals (Guid?)account.Id into accounts
        from account in accounts.DefaultIfEmpty()
        join identity in db.Users on key.RedeemedBy equals (Guid?)identity.Id into identities
        from identity in identities.DefaultIfEmpty()
        join grant in db.Entitlements on key.EntitlementId equals (Guid?)grant.Id into grants
        from grant in grants.DefaultIfEmpty()
        select new OwnerKeyRow
        {
            Id = key.Id, Hint = key.Hint, Product = key.Product.DisplayName, ProductEnabled = key.Product.IsActive,
            Days = key.Days, CanReveal = key.ProtectedKey != null, CreatedAt = key.CreatedAt,
            RedeemBefore = key.RedeemBefore, RedeemedAt = key.RedeemedAt, RevokedAt = key.RevokedAt,
            AccountId = key.RedeemedBy, Email = identity != null ? identity.Email ?? account.Email : account.Email,
            AccountDisabled = account != null && account.DisabledAt != null, HasGrant = grant != null,
            AccessStartsAt = grant != null ? grant.StartsAt : null,
            AccessEndsAt = grant != null ? grant.ExpiresAt : null, GrantRevokedAt = grant != null ? grant.RevokedAt : null
        };

    [HttpGet("/owner/keys/{id:guid}")]
    public async Task<IActionResult> Details(Guid id)
    {
        await Current(true);
        var row = await Rows().SingleOrDefaultAsync(x => x.Id == id);
        return row == null ? NotFound() : View("Details", new OwnerKeyDetails(row, clock.GetUtcNow()));
    }

    [HttpPost("/owner/keys/{id:guid}/reveal"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Reveal(Guid id)
    {
        var owner = await Current(true);
        var row = await Rows().SingleOrDefaultAsync(x => x.Id == id);
        if (row == null) return NotFound();
        try { return View("Details", new OwnerKeyDetails(row, clock.GetUtcNow(), await keys.Reveal(owner, id))); }
        catch (ApiFault fault) when (fault.Code is "key_not_retained" or "key_reveal_unavailable")
        {
            Response.StatusCode = fault.Status;
            return View("Details", new OwnerKeyDetails(row, clock.GetUtcNow(), Error: fault.Code == "key_not_retained"
                ? "This older key was not saved in full and cannot be recovered."
                : "The saved key could not be decrypted. Check the server's encryption certificate and key-ring backup."));
        }
    }
    [HttpPost("/owner/keys"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Issue(string product, int days)
    {
        var owner = await Current(true);
        return View("Issued", (object)await keys.Issue(owner, product, days));
    }
    [HttpPost("/owner/keys/{id:guid}/revoke"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Revoke(Guid id)
    {
        await keys.Revoke(await Current(true), id);
        return Redirect("/owner/keys");
    }
    [HttpGet("/account/redeem")]
    public async Task<IActionResult> Redeem()
    {
        var account = await Current();
        return View(await db.Entitlements.Include(x => x.Product).Where(x => x.AccountId == account.Id && x.RevokedAt == null).OrderByDescending(x => x.ExpiresAt).Take(100).ToListAsync());
    }
    [HttpPost("/account/redeem"), ValidateAntiForgeryToken, EnableRateLimiting("redeem")]
    public async Task<IActionResult> RedeemPost(string key)
    {
        var account = await Current();
        await using var tx = await db.Database.BeginTransactionAsync();
        account = await db.Accounts.FromSqlInterpolated($"SELECT * FROM \"Accounts\" WHERE \"Id\" = {account.Id} FOR UPDATE").SingleAsync();
        await keys.RedeemLocked(account, key);
        await db.SaveChangesAsync(); await tx.CommitAsync();
        return Redirect("/account/redeem");
    }
}
