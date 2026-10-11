using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Apollo.Server.Data;
using Apollo.Server.Licensing;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class ModelKeyTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    private const string Package = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    private const string Container = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    private const string Manifest = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();

    private async Task<ModelKeyImport> Import(string product, byte[] secret)
    {
        using var browser=server.Browser();
        var authority=await browser.GetFromJsonAsync<JsonElement>("/account/model-import-key");
        using var rsa=RSA.Create();rsa.ImportSubjectPublicKeyInfo(Convert.FromBase64String(authority.GetProperty("spki").GetString()!),out _);
        var id=Guid.NewGuid().ToString("N");
        var binding=$"apollo-model-registration-v1\n{id}\n{product}\n{Container}\n{Manifest}";
        var wrapped=rsa.Encrypt(secret.Concat(SHA256.HashData(Encoding.UTF8.GetBytes(binding))).ToArray(),RSAEncryptionPadding.OaepSHA256);
        return new(id,product,Container,[Manifest],Convert.ToBase64String(wrapped));
    }
    private Task<HttpResponseMessage> Register(Customer owner, params ModelKeyImport[] records) => TestServer.Form(owner.Browser,"/owner/models/import",
        new(){["registration"]=JsonSerializer.Serialize(records,DeviceProof.Json)},"/owner/models");
    private async Task<string> GrantAndLease(Customer owner,Customer customer,string product)
    {
        Assert.Equal(HttpStatusCode.Redirect,(await TestServer.Form(owner.Browser,"/owner/grants",new(){["email"]=customer.Email,["productKey"]=product,
            ["days"]="1",["packageSha256"]=Package,["version"]="model-test-1"},"/owner")).StatusCode);
        var response=await customer.Send("lease","/api/leases",new LeaseRequest(customer.DeviceId,product,Package));
        Assert.Equal(HttpStatusCode.OK,response.StatusCode);
        return (await response.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("token").GetString()!;
    }
    private ModelKeyRequest Request(Customer c, ModelKeyImport model,string token)=>new(model.KeyId,model.Product,Container,Manifest,c.DeviceId,DeviceProof.Digest(token));
    private Task<HttpResponseMessage> Open(Customer c,ModelKeyRequest request)=>c.Send("model-key","/api/models/key",request);

    [Theory]
    [InlineData("auto-swing","aim-engine")]
    [InlineData("aim-engine","auto-green")]
    [InlineData("auto-green","auto-swing")]
    public async Task Matching_product_only_and_no_new_authority_created(string product,string other)
    {
        using var owner=new Customer(server);await owner.Create(true);
        using var c=new Customer(server);await c.Create();await c.Register();await c.Activate();
        var secret=RandomNumberGenerator.GetBytes(32);var model=await Import(product,secret);var otherModel=await Import(other,RandomNumberGenerator.GetBytes(32));
        Assert.Equal(HttpStatusCode.Redirect,(await Register(owner,model,otherModel)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await Open(c,Request(c,model,"no lease"))).StatusCode);
        var token=await GrantAndLease(owner,c,product);var request=Request(c,model,token);
        var proof=await c.Proof("model-key",request);
        var response=await c.Api.PostAsJsonAsync("/api/models/key",proof);
        Assert.Equal(HttpStatusCode.OK,response.StatusCode);Assert.True(response.Headers.CacheControl?.NoStore);
        var value=await response.Content.ReadFromJsonAsync<JsonElement>();Assert.Equal(Convert.ToBase64String(secret),value.GetProperty("key").GetString());
        Assert.Equal(model.KeyId,value.GetProperty("keyId").GetString());
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Api.PostAsJsonAsync("/api/models/key",proof)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await Open(c,Request(c,otherModel,token))).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await Open(c,request with { Product=other })).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await Open(c,request with { ContainerSha256=Manifest })).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await Open(c,request with { ManifestSha256=Container })).StatusCode);
        await server.WithDb(async db=>{
            Assert.Equal(1,await db.RunLeases.CountAsync());Assert.Equal(1,await db.Entitlements.CountAsync());
            Assert.DoesNotContain(Convert.ToBase64String(secret),(await db.ProtectedModels.SingleAsync(x=>x.Id==Guid.Parse(model.KeyId))).ProtectedKey);
        });
    }

    [Theory]
    [InlineData("entitlement")][InlineData("expired-entitlement")][InlineData("lease")][InlineData("expired-lease")]
    [InlineData("device")][InlineData("assignment")][InlineData("package")][InlineData("product")][InlineData("model")][InlineData("policy")]
    public async Task Revocation_and_expiry_deny_even_with_a_previously_valid_lease(string revoke)
    {
        using var owner=new Customer(server);await owner.Create(true);
        using var c=new Customer(server);await c.Create();await c.Register();await c.Activate();
        var model=await Import("auto-swing",RandomNumberGenerator.GetBytes(32));Assert.Equal(HttpStatusCode.Redirect,(await Register(owner,model)).StatusCode);
        var token=await GrantAndLease(owner,c,"auto-swing");var request=Request(c,model,token);
        Assert.Equal(HttpStatusCode.OK,(await Open(c,request)).StatusCode);
        await server.WithDb(async db=>{
            switch(revoke) {
                case "entitlement":(await db.Entitlements.SingleAsync()).RevokedAt=server.Clock.Now;break;
                case "expired-entitlement":{var e=await db.Entitlements.SingleAsync();e.StartsAt=server.Clock.Now.AddMinutes(-1);e.ExpiresAt=server.Clock.Now;break;}
                case "lease":(await db.RunLeases.SingleAsync()).RevokedAt=server.Clock.Now;break;
                case "expired-lease":{var l=await db.RunLeases.SingleAsync();l.IssuedAt=server.Clock.Now.AddMinutes(-1);l.ExpiresAt=server.Clock.Now;break;}
                case "device":(await db.DeviceRegistrations.SingleAsync()).RevokedAt=server.Clock.Now;break;
                case "assignment":(await db.DeviceAssignments.SingleAsync()).Generation++;break;
                case "package":(await db.ResourceReleases.SingleAsync()).RetiredAt=server.Clock.Now;break;
                case "product":(await db.Products.SingleAsync(x=>x.Key=="auto-swing")).IsActive=false;break;
                case "model":(await db.ProtectedModels.SingleAsync()).RevokedAt=server.Clock.Now;break;
                case "policy":(await db.Accounts.SingleAsync(x=>x.Id==c.AccountId)).DiagnosticsPolicyVersion="old";break;
            }
            await db.SaveChangesAsync();
        });
        Assert.Equal(HttpStatusCode.Forbidden,(await Open(c,request)).StatusCode);
    }

    [Fact]
    public async Task Imports_are_owner_only_csrf_checked_bound_atomic_and_idempotent()
    {
        using var owner=new Customer(server);await owner.Create(true);
        using var c=new Customer(server);await c.Create();
        var model=await Import("aim-engine",RandomNumberGenerator.GetBytes(32));
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Browser.GetAsync("/owner/models")).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest,(await owner.Browser.PostAsync("/owner/models/import",new FormUrlEncodedContent(new Dictionary<string,string>{{"registration",JsonSerializer.Serialize(new[]{model},DeviceProof.Json)}}))).StatusCode);
        var invalid=await Import("auto-green",RandomNumberGenerator.GetBytes(32));
        Assert.Equal(HttpStatusCode.BadRequest,(await Register(owner,model,invalid with { Product="auto-swing" })).StatusCode);
        await server.WithDb(async db=>Assert.Equal(0,await db.ProtectedModels.CountAsync()));
        Assert.Equal(HttpStatusCode.Redirect,(await Register(owner,model)).StatusCode);
        Assert.Equal(HttpStatusCode.Redirect,(await Register(owner,model)).StatusCode);
        await server.WithDb(async db=>{Assert.Equal(1,await db.ProtectedModels.CountAsync());Assert.Equal(1,await db.AdminAuditEvents.CountAsync(x=>x.Action=="model.register"));});
        Assert.Equal(HttpStatusCode.Redirect,(await TestServer.Form(owner.Browser,$"/owner/models/{Guid.Parse(model.KeyId)}/revoke",new(),"/owner/models")).StatusCode);
        Assert.Equal(HttpStatusCode.Conflict,(await Register(owner,model)).StatusCode);
    }
}
