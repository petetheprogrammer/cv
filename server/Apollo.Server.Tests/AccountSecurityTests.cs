using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Apollo.Server.Data;
using Apollo.Server.Security;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.WebUtilities;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.DependencyInjection;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class AccountSecurityTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();
    private async Task<Customer> New(bool owner = false) { var c = new Customer(server); await c.Create(owner); return c; }
    private void MailEnabled()
    {
        var options=server.Services.GetRequiredService<AccountMailOptions>();options.Enabled=true;options.ApiKey="fixture-only-never-send";options.From="test@example.test";
    }
    private async Task<MailTokenParts> MailToken(Customer c,string purpose)
    {
        MailEnabled();
        Assert.Equal(HttpStatusCode.OK,(await TestServer.Form(c.Browser,"/account/request-email",new(){["email"]=c.Email,["purpose"]=purpose})).StatusCode);
        AccountMailMessage? message=null;
        await server.WithDb(async db=>{
            var row=await db.AccountMailEntries.SingleAsync(x=>x.AccountId==c.AccountId);
            Assert.DoesNotContain(c.Email,row.ProtectedMessage);
            var text=server.Services.GetRequiredService<IDataProtectionProvider>().CreateProtector(AccountMail.Purpose).Unprotect(row.ProtectedMessage);
            message=JsonSerializer.Deserialize<AccountMailMessage>(text);
        });
        var link=System.Text.RegularExpressions.Regex.Match(message!.Text,@"https://[^\s]+").Value; // Actual generated email, never a hand-written token.
        Assert.StartsWith("https://localhost/account/",link);
        var uri=new Uri(link);var query=QueryHelpers.ParseQuery(uri.Query);
        return new(uri.PathAndQuery,query["userId"].ToString(),query["code"].ToString());
    }
    private sealed record MailTokenParts(string Path,string UserId,string Code);

    [Fact] public async Task Verification_is_required_for_existing_sessions_and_is_explicit()
    {
        using var c=await New();
        var token=await MailToken(c,"confirm");
        server.Services.GetRequiredService<PublicHosting>().RequireVerifiedEmail=true;
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Api.GetAsync("/api/account")).StatusCode);
        var browser=c.Browser; // A pre-rollout, unverified cookie must not block verification/logout.
        Assert.Equal(HttpStatusCode.OK,(await browser.GetAsync("/account/request-email")).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await browser.GetAsync("/support")).StatusCode);
        Assert.Equal(HttpStatusCode.OK,(await browser.GetAsync(token.Path)).StatusCode);
        await server.WithDb(async db=>Assert.False((await db.Users.FindAsync(c.AccountId))!.EmailConfirmed));
        var response=await TestServer.Form(browser,"/account/confirm-email",new(){["userId"]=token.UserId,["code"]=token.Code},token.Path);
        Assert.Equal(HttpStatusCode.Redirect,response.StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest,(await TestServer.Form(browser,"/account/confirm-email",new(){["userId"]=token.UserId,["code"]=token.Code},token.Path)).StatusCode);
        await c.Login();
        Assert.Equal(HttpStatusCode.OK,(await c.Api.GetAsync("/api/account")).StatusCode);
    }
    [Fact] public async Task Password_reset_invalidates_native_and_browser_sessions_and_cannot_replay()
    {
        using var c=await New();await server.WithDb(async db=>{(await db.Users.FindAsync(c.AccountId))!.EmailConfirmed=true;await db.SaveChangesAsync();});
        var token=await MailToken(c,"reset");using var browser=server.Browser();
        Assert.Contains("minlength=\"12\"", await browser.GetStringAsync(token.Path));
        foreach (var shortPassword in new[] { "Aa1!abcd", "Aa1!abcdefg" })
        {
            Assert.Equal(HttpStatusCode.BadRequest, (await TestServer.Form(browser, "/account/reset-password", new()
            { ["userId"] = token.UserId, ["code"] = token.Code, ["password"] = shortPassword }, token.Path)).StatusCode);
            Assert.Equal(HttpStatusCode.OK, (await c.Api.GetAsync("/api/account")).StatusCode);
            Assert.Equal(HttpStatusCode.OK, (await c.Browser.GetAsync("/support")).StatusCode);
        }
        var fields=new Dictionary<string,string>{{"userId",token.UserId},{"code",token.Code},{"password","New-fixture-only-Password-42!"}};
        Assert.Equal(HttpStatusCode.Redirect,(await TestServer.Form(browser,"/account/reset-password",fields,token.Path)).StatusCode);
        Assert.Equal(HttpStatusCode.Unauthorized,(await c.Api.GetAsync("/api/account")).StatusCode);
        Assert.Equal(HttpStatusCode.Redirect,(await c.Browser.GetAsync("/support")).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest,(await TestServer.Form(browser,"/account/reset-password",fields,token.Path)).StatusCode);
        Assert.NotEqual(HttpStatusCode.OK,(await c.Api.PostAsync("/connect/token",new FormUrlEncodedContent(new Dictionary<string,string>{{"grant_type","refresh_token"},{"client_id","apollo-desktop"},{"refresh_token",c.RefreshToken}}))).StatusCode);
    }
    [Fact] public async Task Forged_and_expired_identity_tokens_do_not_confirm_or_reset()
    {
        using var c=await New();using var browser=server.Browser();
        Assert.Equal(HttpStatusCode.BadRequest,(await TestServer.Form(browser,"/account/confirm-email",new(){["userId"]=c.AccountId.ToString(),["code"]="forged"},"/account/confirm-email?code=forged")).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest,(await TestServer.Form(browser,"/account/reset-password",new(){["userId"]=c.AccountId.ToString(),["code"]="forged",["password"]=Customer.Password},"/account/reset-password?code=forged")).StatusCode);
        var token=await MailToken(c,"confirm");
        server.Services.GetRequiredService<Microsoft.Extensions.Options.IOptions<DataProtectionTokenProviderOptions>>().Value.TokenLifespan=TimeSpan.FromSeconds(-1);
        Assert.Equal(HttpStatusCode.BadRequest,(await TestServer.Form(browser,"/account/confirm-email",new(){["userId"]=token.UserId,["code"]=token.Code},token.Path)).StatusCode);
    }
    [Fact] public async Task Mail_is_encrypted_bounded_retried_idempotently_and_erased_after_delivery()
    {
        using var c=await New();var token=await MailToken(c,"confirm");
        await TestServer.Form(c.Browser,"/account/request-email",new(){["email"]=c.Email,["purpose"]="confirm"});
        await server.WithDb(async db=>Assert.Equal(1,await db.AccountMailEntries.CountAsync()));
        using var scope=server.Services.CreateScope();var db=scope.ServiceProvider.GetRequiredService<ApolloDbContext>();
        var fake=new MailHandler();using var client=new HttpClient(fake);
        var dispatcher=new AccountMailDispatcher(db,scope.ServiceProvider.GetRequiredService<IDataProtectionProvider>(),scope.ServiceProvider.GetRequiredService<AccountMailOptions>(),server.Clock,client);
        await dispatcher.Dispatch(default);Assert.Equal(1,fake.Calls);Assert.Null((await db.AccountMailEntries.SingleAsync()).SentAt);
        await dispatcher.Dispatch(default);Assert.Equal(1,fake.Calls);
        server.Clock.Now=server.Clock.Now.AddMinutes(3);fake.Success=true;await dispatcher.Dispatch(default);
        Assert.Equal(2,fake.Calls);Assert.Equal(fake.Keys[0],fake.Keys[1]);
        var row=await db.AccountMailEntries.SingleAsync();Assert.NotNull(row.SentAt);Assert.Empty(row.ProtectedMessage);
        Assert.Contains(token.Code,fake.LastBody); // fake in-memory transport only, never logs/artifacts.
    }
    [Fact] public async Task Email_requests_do_not_reveal_account_existence_or_unbounded_send()
    {
        using var c=await New();MailEnabled();using var browser=server.Browser();
        var a=await TestServer.Form(browser,"/account/request-email",new(){["email"]=c.Email,["purpose"]="confirm"});
        var b=await TestServer.Form(browser,"/account/request-email",new(){["email"]="absent@example.test",["purpose"]="confirm"});
        Assert.Equal(a.StatusCode,b.StatusCode);
        Assert.Equal(await a.Content.ReadAsStringAsync(),await b.Content.ReadAsStringAsync());
        await server.WithDb(async db=>Assert.Equal(1,await db.AccountMailEntries.CountAsync()));
    }
    [Fact] public async Task Owner_mfa_cannot_be_bypassed_by_password_only_and_recovery_is_single_use()
    {
        using var c=await New(true);server.Services.GetRequiredService<PublicHosting>().RequireOwnerMfa=true;
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Browser.GetAsync("/owner")).StatusCode);
        string secret;string recovery;
        var setup=await TestServer.Form(c.Browser,"/account/authenticator/start",new(){["password"]=Customer.Password},"/account/authenticator");
        Assert.Equal(HttpStatusCode.OK,setup.StatusCode);
        secret=System.Text.RegularExpressions.Regex.Match(await setup.Content.ReadAsStringAsync(),"<code>([^<]+)</code>").Groups[1].Value;Assert.NotEmpty(secret);
        var enable=await TestServer.Form(c.Browser,"/account/authenticator/enable",new(){["password"]=Customer.Password,["code"]=Totp(secret)},"/account/authenticator");
        Assert.Equal(HttpStatusCode.OK,enable.StatusCode);
        recovery=System.Text.RegularExpressions.Regex.Match(await enable.Content.ReadAsStringAsync(),"<code>([^<]+)</code>").Groups[1].Value;Assert.NotEmpty(recovery);
        Assert.Equal(HttpStatusCode.OK,(await c.Browser.GetAsync("/owner")).StatusCode);
        using var browser=server.Browser();
        async Task Start() { var r=await TestServer.Form(browser,"/account/login",new(){["email"]=c.Email,["password"]=Customer.Password});Assert.StartsWith("/account/two-factor",r.Headers.Location!.OriginalString); }
        await Start();Assert.Equal(HttpStatusCode.Redirect,(await browser.GetAsync("/owner")).StatusCode);
        Assert.Equal(HttpStatusCode.Redirect,(await TestServer.Form(browser,"/account/two-factor",new(){["code"]=recovery,["recovery"]="true"})).StatusCode);
        Assert.Equal(HttpStatusCode.OK,(await browser.GetAsync("/owner")).StatusCode);
        await TestServer.Form(browser,"/account/logout",new(),"/account/two-factor");await Start();
        Assert.Equal(HttpStatusCode.OK,(await TestServer.Form(browser,"/account/two-factor",new(){["code"]=recovery,["recovery"]="true"})).StatusCode);
        Assert.Equal(HttpStatusCode.Redirect,(await browser.GetAsync("/owner")).StatusCode);
    }
    [Fact] public async Task Rejected_authenticator_password_has_a_real_denial_page_without_enabling_mfa()
    {
        using var c = await New(true);
        var setup = await TestServer.Form(c.Browser, "/account/authenticator/start", new() { ["password"] = Customer.Password }, "/account/authenticator");
        Assert.Equal(HttpStatusCode.OK, setup.StatusCode);
        var enable = await TestServer.Form(c.Browser, "/account/authenticator/enable", new() { ["password"] = "Incorrect-test-password-1!", ["code"] = "000000" }, "/account/authenticator");
        Assert.Equal(HttpStatusCode.Redirect, enable.StatusCode);
        Assert.Contains("/account/access-denied", enable.Headers.Location!.OriginalString);
        var denial = await c.Browser.GetAsync(enable.Headers.Location);
        Assert.Equal(HttpStatusCode.Forbidden, denial.StatusCode);
        Assert.Contains("Action not completed", await denial.Content.ReadAsStringAsync());
        Assert.True(denial.Headers.CacheControl!.NoStore);
        await server.WithDb(async db => Assert.False((await db.Users.SingleAsync()).TwoFactorEnabled));
    }
    [Theory]
    [InlineData("/Account/AccessDenied")]
    [InlineData("/account/access-denied")]
    public async Task Denial_page_handles_existing_bookmarks_without_reflecting_return_urls(string path)
    {
        using var browser = server.Browser();
        var response = await browser.GetAsync(path + "?ReturnUrl=https%3A%2F%2Fnot-apollo.example%2Fsecret-marker");
        Assert.Equal(HttpStatusCode.Forbidden, response.StatusCode);
        Assert.Null(response.Headers.Location);
        var html = await response.Content.ReadAsStringAsync();
        Assert.DoesNotContain("not-apollo", html); Assert.DoesNotContain("secret-marker", html);
    }
    internal static string Totp(string key)
    {
        const string alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";int bits=0,value=0;var bytes=new List<byte>();
        foreach(var c in key){value=(value<<5)|alphabet.IndexOf(c);bits+=5;if(bits>=8){bits-=8;bytes.Add((byte)(value>>bits));}}
        var counter=BitConverter.GetBytes(IPAddress.HostToNetworkOrder(DateTimeOffset.UtcNow.ToUnixTimeSeconds()/30));
        var hash=HMACSHA1.HashData(bytes.ToArray(),counter);int offset=hash[^1]&15;
        int number=((hash[offset]&127)<<24)|(hash[offset+1]<<16)|(hash[offset+2]<<8)|hash[offset+3];return (number%1000000).ToString("D6");
    }
    private sealed class MailHandler:HttpMessageHandler
    {
        public bool Success;public int Calls;public List<string> Keys=[];public string LastBody="";
        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request,CancellationToken ct)
        { Assert.Equal("https://api.resend.com/emails",request.RequestUri!.ToString());Calls++;Keys.Add(request.Headers.GetValues("Idempotency-Key").Single());LastBody=await request.Content!.ReadAsStringAsync(ct);return new(Success?HttpStatusCode.OK:HttpStatusCode.ServiceUnavailable); }
    }
}
