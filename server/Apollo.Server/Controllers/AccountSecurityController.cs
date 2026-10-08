using System.Security.Claims;
using System.Text;
using Apollo.Server.Data;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.WebUtilities;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Controllers;

public sealed partial class AccountController
{
    [HttpGet("/account/access-denied"), HttpGet("/Account/AccessDenied")]
    public IActionResult AccessDenied()
    {
        Response.StatusCode = StatusCodes.Status403Forbidden;
        return View("AccessDenied"); // Never reflect arbitrary ReturnUrl or request details.
    }

    private string MailLink(string path, AuthUser user, string code) => QueryHelpers.AddQueryString(
        security.Issuer.TrimEnd('/') + path, new Dictionary<string, string?>
        { ["userId"] = user.Id.ToString(), ["code"] = WebEncoders.Base64UrlEncode(Encoding.UTF8.GetBytes(code)) });
    private Task QueueVerification(AuthUser user) => QueueVerificationCore(user);
    private async Task QueueVerificationCore(AuthUser user)
        => await mail.Queue(user, "confirm", MailLink("/account/confirm-email", user, await users.GenerateEmailConfirmationTokenAsync(user)));
    private static string Decode(string code)
    {
        if (code.Length > 4096) return "";
        try { return Encoding.UTF8.GetString(WebEncoders.Base64UrlDecode(code)); }
        catch (FormatException) { return ""; }
    }

    [HttpGet("/account/request-email")]
    public IActionResult RequestEmail() => View("RequestEmail");
    [HttpPost("/account/request-email"), ValidateAntiForgeryToken]
    public async Task<IActionResult> RequestEmailPost(string? email, string? purpose)
    {
        if (email is { Length: > 0 and <= 320 })
        {
            var user = await users.FindByEmailAsync(email);
            if (user != null && await db.Accounts.AnyAsync(x => x.Id == user.Id && x.DisabledAt == null))
            {
                if (purpose == "reset" && user.EmailConfirmed)
                    await mail.Queue(user, "reset", MailLink("/account/reset-password", user, await users.GeneratePasswordResetTokenAsync(user)));
                else if (purpose == "confirm" && !user.EmailConfirmed) await QueueVerification(user);
            }
        }
        return View("MailRequested"); // Same response for missing/disabled/confirmed accounts.
    }

    [HttpGet("/account/confirm-email")]
    public IActionResult ConfirmEmail(Guid userId, string code) => View("ConfirmEmail", new MailToken(userId, code));
    [HttpPost("/account/confirm-email"), ValidateAntiForgeryToken]
    public async Task<IActionResult> ConfirmEmailPost(Guid userId, string code)
    {
        var user = await users.FindByIdAsync(userId.ToString());
        if (user == null || user.EmailConfirmed || !(await users.ConfirmEmailAsync(user, Decode(code ?? ""))).Succeeded)
            return BadRequest("This verification link is invalid or expired. Request a new one.");
        return Redirect("/account/login");
    }
    [HttpGet("/account/reset-password")]
    public IActionResult ResetPassword(Guid userId, string code) => View("ResetPassword", new MailToken(userId, code));
    [HttpPost("/account/reset-password"), ValidateAntiForgeryToken]
    public async Task<IActionResult> ResetPasswordPost(Guid userId, string code, string password)
    {
        var user = await users.FindByIdAsync(userId.ToString());
        if (user == null || !user.EmailConfirmed || password is not { Length: >= 12 and <= 1024 } ||
            !(await users.ResetPasswordAsync(user, Decode(code ?? ""), password)).Succeeded)
            return BadRequest("Invalid/expired link or password. Use a new link and a strong password.");
        await signIn.SignOutAsync();
        return Redirect("/account/login"); // Security stamp revokes existing native/browser sessions.
    }

    [HttpGet("/account/two-factor")]
    public IActionResult TwoFactor(string? returnUrl = null) => View("TwoFactor", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));
    [HttpPost("/account/two-factor"), ValidateAntiForgeryToken]
    public async Task<IActionResult> TwoFactorPost(string? code, bool recovery, string? returnUrl = null)
    {
        var user = await signIn.GetTwoFactorAuthenticationUserAsync();
        if (user == null || code is not { Length: > 0 and <= 100 }) return BadRequest("Restart sign-in.");
        var account = await db.Accounts.FindAsync(user.Id);
        if (account == null || account.DisabledAt != null || hosting.RequireVerifiedEmail && !user.EmailConfirmed || await users.IsLockedOutAsync(user)) return Forbid();
        var result = recovery ? await signIn.TwoFactorRecoveryCodeSignInAsync(code.Trim())
            : await signIn.TwoFactorAuthenticatorSignInAsync(code.Replace(" ", "").Replace("-", ""), false, false);
        if (!result.Succeeded)
        {
            if (recovery) await users.AccessFailedAsync(user);
            ViewData["Error"] = "Code not accepted. Try again or restart sign-in.";
            return View("TwoFactor", (object)(Url.IsLocalUrl(returnUrl) ? returnUrl! : "/support"));
        }
        await users.ResetAccessFailedCountAsync(user);
        await signIn.SignInWithClaimsAsync(user, false, new[] { new Claim("auth_time", time.GetUtcNow().ToUnixTimeSeconds().ToString()), new Claim("amr", "mfa") });
        return ContinueAfterSignIn(returnUrl);
    }

    [Authorize, HttpGet("/account/authenticator")]
    public async Task<IActionResult> Authenticator()
    {
        var user = await users.GetUserAsync(User);
        if (user == null) return Forbid();
        ViewData["Enabled"] = user.TwoFactorEnabled;
        return View("Authenticator"); // GET never creates or displays a secret.
    }
    [Authorize, HttpPost("/account/authenticator/start"), ValidateAntiForgeryToken]
    public async Task<IActionResult> StartAuthenticator(string password)
    {
        var user = await users.GetUserAsync(User);
        if (user == null || user.TwoFactorEnabled || password?.Length > 1024 || !(await signIn.CheckPasswordSignInAsync(user, password ?? "", true)).Succeeded) return Forbid();
        if (string.IsNullOrEmpty(await users.GetAuthenticatorKeyAsync(user))) await users.ResetAuthenticatorKeyAsync(user);
        // ResetAuthenticatorKeyAsync changes Identity's security stamp. Renew the
        // password-authenticated setup session, otherwise the next POST is rejected.
        await signIn.SignInWithClaimsAsync(user, false, new[] { new Claim("auth_time", time.GetUtcNow().ToUnixTimeSeconds().ToString()) });
        ViewData["Key"] = await users.GetAuthenticatorKeyAsync(user);
        return View("Authenticator");
    }
    [Authorize, HttpPost("/account/authenticator/enable"), ValidateAntiForgeryToken]
    public async Task<IActionResult> EnableAuthenticator(string password, string code)
    {
        var user = await users.GetUserAsync(User);
        if (user == null || user.TwoFactorEnabled || password?.Length > 1024 || code?.Length > 20 ||
            !(await signIn.CheckPasswordSignInAsync(user, password ?? "", true)).Succeeded) return Forbid();
        if (!await users.VerifyTwoFactorTokenAsync(user, users.Options.Tokens.AuthenticatorTokenProvider, (code ?? "").Replace(" ", "")))
        { await users.AccessFailedAsync(user); return BadRequest("Authenticator code not accepted."); }
        await users.SetTwoFactorEnabledAsync(user, true);
        ViewData["RecoveryCodes"] = await users.GenerateNewTwoFactorRecoveryCodesAsync(user, 10);
        await signIn.SignInWithClaimsAsync(user, false, new[] { new Claim("auth_time", time.GetUtcNow().ToUnixTimeSeconds().ToString()), new Claim("amr", "mfa") });
        return View("RecoveryCodes"); // Display only once, no logs/TempData.
    }
}

public sealed record MailToken(Guid UserId, string Code);
