using System.Security.Claims;
using Apollo.Server.Community;
using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Controllers;

public sealed record CommunityPage(bool Enabled, bool Paid, DiscordLink? Link, string InviteUrl, string? Result);

[Authorize(Policy = "Community")]
[EnableRateLimiting("browser")]
public sealed class CommunityController(ApolloDbContext db, CommunityAccess access, DiscordLinkService links, DiscordOptions options, TimeProvider clock) : Controller
{
    private async Task<Account> Current()
    {
        if (!Guid.TryParse(User.FindFirstValue(ClaimTypes.NameIdentifier), out var id)) throw new ApiFault(401, "sign_in_required");
        return await db.Accounts.SingleOrDefaultAsync(x => x.Id == id && x.DisabledAt == null) ?? throw new ApiFault(403, "account_unavailable");
    }

    [HttpGet("/community")]
    public async Task<IActionResult> Index(string? result)
    {
        var account = await Current();
        if (options.Enabled) AllowDiscordRedirect();
        return View(new CommunityPage(options.Enabled, await access.IsPaid(account.Id),
            await db.DiscordLinks.AsNoTracking().SingleOrDefaultAsync(x => x.AccountId == account.Id),
            options.Enabled ? options.InviteUrl : "", result is "linked" or "link_failed" ? result : null));
    }

    [HttpPost("/community/link"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Link(bool acceptLinking)
    {
        var account = await Current();
        if (!options.Enabled) return StatusCode(503);
        if (!acceptLinking) return BadRequest("Confirm Discord account linking first.");
        if (!long.TryParse(User.FindFirstValue("auth_time"), out var when) || clock.GetUtcNow().ToUnixTimeSeconds() - when > 300)
            return Redirect("/account/login?returnUrl=%2Fcommunity");
        var nonce = await links.Begin(account.Id);
        var properties = new AuthenticationProperties { RedirectUri = "/community" };
        properties.Items["apollo_account"] = account.Id.ToString();
        properties.Items["link_nonce"] = nonce;
        AllowDiscordRedirect();
        return Challenge(properties, DiscordAuthentication.Scheme);
    }

    private void AllowDiscordRedirect()
    {
        // Some browsers enforce form-action across the POST -> OAuth GET redirect.
        // Allow only Discord on this feature's pages, never on password/support forms.
        Response.Headers.ContentSecurityPolicy = Response.Headers.ContentSecurityPolicy.ToString()
            .Replace("form-action 'self';", "form-action 'self' https://discord.com;", StringComparison.Ordinal);
    }

    [HttpPost("/community/disconnect"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Disconnect()
    {
        var account = await Current();
        await links.Disconnect(account.Id);
        return Redirect("/community");
    }
}
