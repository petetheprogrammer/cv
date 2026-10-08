using System.Security.Claims;
using Apollo.Server.Data;
using Apollo.Server.Licensing;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Controllers;

[Authorize, EnableRateLimiting("browser")]
public sealed class KeysController(ApolloDbContext db, RedemptionService keys, PublicHosting hosting) : Controller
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
        ViewData["Products"] = await db.Products.Where(x => x.IsActive).ToListAsync();
        return View(await db.RedemptionKeys.Include(x => x.Product).OrderByDescending(x => x.CreatedAt).Take(100).ToListAsync());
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
