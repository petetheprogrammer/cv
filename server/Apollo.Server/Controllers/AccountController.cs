using System.Security.Claims;
using System.Text.RegularExpressions;
using Apollo.Server.Data;
using Apollo.Server.Models;
using Apollo.Server.Security;
using Microsoft.AspNetCore;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.EntityFrameworkCore;
using OpenIddict.Abstractions;
using OpenIddict.Server.AspNetCore;
using static OpenIddict.Abstractions.OpenIddictConstants;

namespace Apollo.Server.Controllers;

[EnableRateLimiting("browser")]
public sealed partial class AccountController(UserManager<AuthUser> users, SignInManager<AuthUser> signIn, ApolloDbContext db, TimeProvider time,
    PublicHosting hosting, SecurityOptions security, AccountMail mail) : Controller
{
    [HttpGet("/account/login")]
    public IActionResult Login(string? returnUrl = null) => View("Login", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));

    [HttpPost("/account/login"), ValidateAntiForgeryToken]
    public async Task<IActionResult> LoginPost(string email, string password, string? returnUrl = null)
    {
        var user = email?.Length <= 320 ? await users.FindByEmailAsync(email) : null;
        if (user is null || password?.Length > 1024 || !(await signIn.CheckPasswordSignInAsync(user, password ?? "", true)).Succeeded)
        {
            ViewData["Error"] = "Email or password is incorrect. If sign-in is temporarily locked, try again later.";
            return View("Login", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));
        }
        var account = await db.Accounts.FindAsync(user.Id);
        if (account is null || account.DisabledAt is not null) return Forbid();
        if (hosting.RequireVerifiedEmail && !user.EmailConfirmed)
        {
            var delivery = await QueueVerification(user);
            return View("VerificationRequired", new VerificationNotice(
                Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support", delivery));
        }
        var login = await signIn.PasswordSignInAsync(user, password!, false, true);
        if (login.RequiresTwoFactor) return RedirectToAction(nameof(TwoFactor), new { returnUrl });
        if (!login.Succeeded) return Forbid();
        await signIn.SignInWithClaimsAsync(user, false, new[] { new Claim(Claims.AuthenticationTime, time.GetUtcNow().ToUnixTimeSeconds().ToString()) });
        return ContinueAfterSignIn(returnUrl);
    }

    [HttpGet("/account/register")]
    public IActionResult Register(string? returnUrl = null) => View("Register", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));

    [HttpPost("/account/register"), ValidateAntiForgeryToken]
    public async Task<IActionResult> RegisterPost(string email, string password, bool acceptDiagnostics, string? returnUrl = null,
        string? policyVersion = null, string? confirmEmail = null, string? confirmPassword = null)
    {
        if (!acceptDiagnostics || policyVersion != Diagnostics.ProfilePolicy.Version || string.IsNullOrWhiteSpace(email) || email.Length > 320 || password?.Length > 1024)
            return BadRequest("A valid email, password and technical-profile acceptance are required.");
        email = email.Trim();
        confirmEmail = confirmEmail?.Trim();
        ViewData["Email"] = email;
        ViewData["ConfirmEmail"] = confirmEmail is { Length: <= 320 } ? confirmEmail : "";
        if (string.IsNullOrWhiteSpace(confirmEmail) || confirmEmail.Length > 320 ||
            users.NormalizeEmail(email) != users.NormalizeEmail(confirmEmail))
        {
            ViewData["Error"] = "Email addresses must match. Enter your email twice.";
            return View("Register", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));
        }
        if (string.IsNullOrEmpty(password) || string.IsNullOrEmpty(confirmPassword) || confirmPassword.Length > 1024 ||
            !string.Equals(password, confirmPassword, StringComparison.Ordinal))
        {
            ViewData["Error"] = "Passwords must match. Enter your password twice.";
            return View("Register", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));
        }
        await using var tx = await db.Database.BeginTransactionAsync();
        var user = new AuthUser { Id = Guid.NewGuid(), UserName = email, Email = email };
        var result = await users.CreateAsync(user, password ?? "");
        if (!result.Succeeded)
        {
            ViewData["Error"] = "Could not create this account. Use a unique email and a password of at least 8 characters with upper/lowercase letters, a digit and a symbol.";
            return View("Register", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));
        }
        db.Accounts.Add(new Account { Id = user.Id, Subject = user.Id.ToString(), Email = email,
            DiagnosticsAcceptedAt = time.GetUtcNow(), DiagnosticsPolicyVersion = Diagnostics.ProfilePolicy.Version });
        await db.SaveChangesAsync();
        await tx.CommitAsync();
        if (hosting.RequireVerifiedEmail)
        {
            var delivery = await QueueVerification(user);
            return View("VerificationRequired", new VerificationNotice(
                Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support", delivery));
        }
        // The password was just verified by Identity during creation. Continue the
        // existing local/PKCE flow without asking the user to enter it again.
        await signIn.SignInWithClaimsAsync(user, false, new[] { new Claim(Claims.AuthenticationTime, time.GetUtcNow().ToUnixTimeSeconds().ToString()) });
        return ContinueAfterSignIn(returnUrl);
    }

    [HttpGet("/account/technical-profile")]
    public IActionResult TechnicalProfile() => View("TechnicalProfile");

    [Authorize, HttpGet("/account/profile")]
    public async Task<IActionResult> Profile(string? returnUrl = null)
    {
        if (!Guid.TryParse(User.FindFirstValue(ClaimTypes.NameIdentifier), out var id)) return Forbid();
        var account = await db.Accounts.SingleOrDefaultAsync(x => x.Id == id && x.DisabledAt == null);
        if (account is null) return Forbid();
        var destination = Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support";
        if (Diagnostics.ProfilePolicy.Accepted(account)) return LocalRedirect(destination);
        return View("Profile", (object)destination);
    }

    [Authorize, HttpPost("/account/profile"), ValidateAntiForgeryToken]
    public async Task<IActionResult> AcceptProfile(bool acceptDiagnostics, string? policyVersion = null, string? returnUrl = null)
    {
        if (!acceptDiagnostics || policyVersion != Diagnostics.ProfilePolicy.Version)
            return BadRequest("Explicit acceptance of the current technical-profile policy is required.");
        if (!Guid.TryParse(User.FindFirstValue(ClaimTypes.NameIdentifier), out var id)) return Forbid();
        await using var tx = await db.Database.BeginTransactionAsync();
        var account = await db.Accounts.FromSqlInterpolated($"SELECT * FROM \"Accounts\" WHERE \"Id\" = {id} FOR UPDATE").SingleOrDefaultAsync();
        if (account is null || account.DisabledAt is not null) return Forbid();
        if (!Diagnostics.ProfilePolicy.Accepted(account))
        {
            account.DiagnosticsAcceptedAt = time.GetUtcNow();
            account.DiagnosticsPolicyVersion = Diagnostics.ProfilePolicy.Version;
            db.AdminAuditEvents.Add(new AdminAuditEvent { ActorAccountId = id, Action = "sharing.accept", SubjectType = "account", SubjectId = id.ToString(), OccurredAt = time.GetUtcNow() });
            await db.SaveChangesAsync();
        }
        await tx.CommitAsync();
        return ContinueAfterSignIn(returnUrl);
    }

    private IActionResult ContinueAfterSignIn(string? returnUrl)
    {
        var destination = Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support";
        // End the credential/policy POST with a document, not a redirect chain
        // to the loopback callback. Chromium enforces form-action 'self' across
        // redirects. A separate same-origin GET preserves that strict policy
        // without allowing password forms to submit to another origin.
        return destination.StartsWith("/connect/authorize?", StringComparison.Ordinal)
            ? View("NativeContinue", (object)destination)
            : LocalRedirect(destination);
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
        if (!Guid.TryParse(id, out var accountId)) return Forbid();
        var account = await db.Accounts.SingleOrDefaultAsync(x => x.Id == accountId && x.DisabledAt == null);
        if (account is null) return Forbid();
        var nativeUser = await users.FindByIdAsync(id!);
        if (nativeUser == null || hosting.RequireVerifiedEmail && !nativeUser.EmailConfirmed) return Forbid();
        // Read-only GETs/login never silently accept a changed or withdrawn policy.
        // Retain the complete validated OAuth/PKCE query through explicit acceptance.
        if (!Diagnostics.ProfilePolicy.Accepted(account))
            return RedirectToAction(nameof(Profile), new { returnUrl = Request.Path + Request.QueryString });
        var identity = new ClaimsIdentity(OpenIddictServerAspNetCoreDefaults.AuthenticationScheme);
        identity.SetClaim(Claims.Subject, id);
        identity.SetClaim("dkey", key);
        identity.SetClaim("astamp", DeviceProof.Digest(nativeUser.SecurityStamp ?? ""));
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
        var tokenUser = await users.FindByIdAsync(id!);
        if (tokenUser == null || result.Principal?.GetClaim("astamp") != DeviceProof.Digest(tokenUser.SecurityStamp ?? "") ||
            hosting.RequireVerifiedEmail && !tokenUser.EmailConfirmed) return Forbid();
        var principal = result.Principal!;
        var profile = (string?)request.GetParameter(NativeSessionPolicy.ProfileParameter);
        var device = (string?)request.GetParameter("device_key");
        if (request.IsAuthorizationCodeGrantType() && profile is not null &&
            !NativeSessionPolicy.Bind(HttpContext, principal, profile, device ?? "", time.GetUtcNow(), (string?)request.GetParameter(NativeSessionPolicy.LifetimeParameter)))
            return SessionRejected();
        if (NativeSessionPolicy.Bound(principal))
        {
            if (!NativeSessionPolicy.Valid(HttpContext, principal, time.GetUtcNow()) ||
                profile != principal.GetClaim(NativeSessionPolicy.ProfileClaim) || device != principal.GetClaim("dkey"))
                return SessionRejected();
            var remaining = TimeSpan.FromSeconds(NativeSessionPolicy.Expires(principal) - time.GetUtcNow().ToUnixTimeSeconds());
            principal.SetRefreshTokenLifetime(remaining);
            principal.SetAccessTokenLifetime(remaining < TimeSpan.FromMinutes(30) ? remaining : TimeSpan.FromMinutes(30));
        }
        return SignIn(result.Principal!, OpenIddictServerAspNetCoreDefaults.AuthenticationScheme);
    }

    private ForbidResult SessionRejected() => Forbid(new AuthenticationProperties(new Dictionary<string, string?>
    {
        [OpenIddictServerAspNetCoreConstants.Properties.Error] = Errors.InvalidGrant,
        [OpenIddictServerAspNetCoreConstants.Properties.ErrorDescription] = "Sign in again to verify this PC and connection."
    }), OpenIddictServerAspNetCoreDefaults.AuthenticationScheme);
}
