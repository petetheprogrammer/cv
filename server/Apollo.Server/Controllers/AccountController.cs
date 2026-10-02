using System.Security.Claims;
using System.Text.RegularExpressions;
using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.AspNetCore;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.EntityFrameworkCore;
using OpenIddict.Abstractions;
using OpenIddict.Server.AspNetCore;
using static OpenIddict.Abstractions.OpenIddictConstants;

namespace Apollo.Server.Controllers;

[EnableRateLimiting("browser")]
public sealed class AccountController(UserManager<AuthUser> users, SignInManager<AuthUser> signIn, ApolloDbContext db, TimeProvider time) : Controller
{
    [HttpGet("/account/login")]
    public IActionResult Login(string? returnUrl = null) => View("Login", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));

    [HttpPost("/account/login"), ValidateAntiForgeryToken]
    public async Task<IActionResult> LoginPost(string email, string password, string? returnUrl = null)
    {
        var user = email?.Length <= 320 ? await users.FindByEmailAsync(email) : null;
        if (user is null || password?.Length > 1024 || !(await signIn.CheckPasswordSignInAsync(user, password ?? "", true)).Succeeded)
        {
            ViewData["Error"] = "Sign-in failed. Check your credentials or try again later.";
            return View("Login", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));
        }
        var account = await db.Accounts.FindAsync(user.Id);
        if (account is null || account.DisabledAt is not null) return Forbid();
        await signIn.SignInWithClaimsAsync(user, false, new[] { new Claim(Claims.AuthenticationTime, time.GetUtcNow().ToUnixTimeSeconds().ToString()) });
        return LocalRedirect(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support");
    }

    [HttpGet("/account/register")]
    public IActionResult Register(string? returnUrl = null) => View("Register", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));

    [HttpPost("/account/register"), ValidateAntiForgeryToken]
    public async Task<IActionResult> RegisterPost(string email, string password, bool acceptDiagnostics, string? returnUrl = null, string? policyVersion = null)
    {
        if (!acceptDiagnostics || policyVersion != Diagnostics.ProfilePolicy.Version || string.IsNullOrWhiteSpace(email) || email.Length > 320 || password?.Length > 1024)
            return BadRequest("A valid email, password and technical-profile acceptance are required.");
        await using var tx = await db.Database.BeginTransactionAsync();
        var user = new AuthUser { Id = Guid.NewGuid(), UserName = email, Email = email };
        var result = await users.CreateAsync(user, password ?? "");
        if (!result.Succeeded)
        {
            ViewData["Error"] = "Could not create this account. Use a unique email and a password of at least 12 characters with upper/lowercase letters, a digit and a symbol.";
            return View("Register", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));
        }
        db.Accounts.Add(new Account { Id = user.Id, Subject = user.Id.ToString(), Email = email,
            DiagnosticsAcceptedAt = time.GetUtcNow(), DiagnosticsPolicyVersion = Diagnostics.ProfilePolicy.Version });
        await db.SaveChangesAsync();
        await tx.CommitAsync();
        return RedirectToAction(nameof(Login), new { returnUrl = Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support" });
    }

    [HttpPost("/account/logout"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Logout() { await signIn.SignOutAsync(); return Redirect("/account/login"); }

    [HttpGet("/connect/authorize")]
    public async Task<IActionResult> AuthorizeNative()
    {
        var request = HttpContext.GetOpenIddictServerRequest()!;
        var key = (string?)request.GetParameter("device_key");
        if (key is null || !Regex.IsMatch(key, "^[a-f0-9]{64}$")) return BadRequest("A device key is required.");
        var cookie = await HttpContext.AuthenticateAsync(IdentityConstants.ApplicationScheme);
        // prompt=login is removed only in the local login return URL, preventing a loop.
        if (!cookie.Succeeded || request.HasPromptValue(PromptValues.Login))
        {
            var query = Request.Query.Where(x => x.Key != "prompt").Select(x => KeyValuePair.Create(x.Key, x.Value));
            var returnUrl = Request.Path + QueryString.Create(query);
            return Challenge(new AuthenticationProperties { RedirectUri = returnUrl }, IdentityConstants.ApplicationScheme);
        }
        var id = cookie.Principal!.FindFirstValue(ClaimTypes.NameIdentifier);
        if (!Guid.TryParse(id, out var accountId) || !await db.Accounts.AnyAsync(x => x.Id == accountId && x.DisabledAt == null)) return Forbid();
        var identity = new ClaimsIdentity(OpenIddictServerAspNetCoreDefaults.AuthenticationScheme);
        identity.SetClaim(Claims.Subject, id);
        identity.SetClaim("dkey", key);
        if (!long.TryParse(cookie.Principal.FindFirstValue(Claims.AuthenticationTime), out var authenticationTime)) return Forbid();
        identity.SetClaim(Claims.AuthenticationTime, authenticationTime);
        identity.SetDestinations(_ => new[] { Destinations.AccessToken });
        var principal = new ClaimsPrincipal(identity);
        principal.SetScopes(request.GetScopes().Intersect(new[] { Scopes.OpenId, Scopes.OfflineAccess, "apollo" }));
        principal.SetResources("apollo-api");
        return SignIn(principal, OpenIddictServerAspNetCoreDefaults.AuthenticationScheme);
    }

    [HttpPost("/connect/token"), IgnoreAntiforgeryToken]
    public async Task<IActionResult> Token()
    {
        var request = HttpContext.GetOpenIddictServerRequest()!;
        if (!request.IsAuthorizationCodeGrantType() && !request.IsRefreshTokenGrantType()) return BadRequest();
        var result = await HttpContext.AuthenticateAsync(OpenIddictServerAspNetCoreDefaults.AuthenticationScheme);
        var id = result.Principal?.GetClaim(Claims.Subject);
        if (!Guid.TryParse(id, out var accountId) || !await db.Accounts.AnyAsync(x => x.Id == accountId && x.DisabledAt == null)) return Forbid();
        return SignIn(result.Principal!, OpenIddictServerAspNetCoreDefaults.AuthenticationScheme);
    }
}
