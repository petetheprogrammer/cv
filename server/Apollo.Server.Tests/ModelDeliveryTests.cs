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

public sealed class ModelDeliveryTests:IAsyncLifetime
{
    private readonly TestServer server=new();
    private const string Package="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    public Task InitializeAsync()=>server.InitializeAsync();
    public Task DisposeAsync()=>((IAsyncLifetime)server).DisposeAsync();
    private string Root=>Path.Combine(server.Root,"model-delivery");
    private async Task<ModelBundle> Stage(Customer owner,string id="mlb-v1",string product="auto-swing")
    {
        var keyId=Guid.NewGuid().ToString("N");
        var manifest=JsonSerializer.SerializeToUtf8Bytes(new{schema="apollo.aim-model/1",model="ball.onnx",sha256=Package});
        var header=JsonSerializer.SerializeToUtf8Bytes(new{version=1,keyId,product,kind="onnx",sha256=Package,size=4});
        var container="APENNX01"u8.ToArray().Concat(BitConverter.GetBytes(header.Length)).Concat(header).Concat(new byte[32]).ToArray();
        var files=new Dictionary<string,byte[]>{{"ball.json",manifest},{"ball.ennx",container}};
        var hashes=files.ToDictionary(x=>x.Key,x=>Convert.ToHexStringLower(SHA256.HashData(x.Value)));
        using var browser=server.Browser();var authority=await browser.GetFromJsonAsync<JsonElement>("/account/model-import-key");
        using var rsa=RSA.Create();rsa.ImportSubjectPublicKeyInfo(Convert.FromBase64String(authority.GetProperty("spki").GetString()!),out _);
        var binding=$"apollo-model-registration-v1\n{keyId}\n{product}\n{hashes["ball.ennx"]}\n{hashes["ball.json"]}";
        var wrapped=rsa.Encrypt(RandomNumberGenerator.GetBytes(32).Concat(SHA256.HashData(Encoding.UTF8.GetBytes(binding))).ToArray(),RSAEncryptionPadding.OaepSHA256);
        var registration=new ModelKeyImport(keyId,product,hashes["ball.ennx"],[hashes["ball.json"]],Convert.ToBase64String(wrapped));
        Assert.Equal(HttpStatusCode.Redirect,(await TestServer.Form(owner.Browser,"/owner/models/import",new(){["registration"]=JsonSerializer.Serialize(new[]{registration},DeviceProof.Json)},"/owner/models")).StatusCode);
        var bundle=new ModelBundle(1,id,product,"default","v1","0.4.15",keyId,"ball.json","ball.ennx",files.Select(x=>new ModelFile(x.Key,hashes[x.Key],x.Value.Length)).ToArray(),new());
        var directory=Path.Combine(Root,"versions",id);Directory.CreateDirectory(directory);
        foreach(var file in files)await File.WriteAllBytesAsync(Path.Combine(directory,file.Key),file.Value);
        await File.WriteAllTextAsync(Path.Combine(directory,"bundle.json"),JsonSerializer.Serialize(bundle,DeviceProof.Json));
        return bundle;
    }
    private Task<HttpResponseMessage> Select(Customer owner,string id)=>TestServer.Form(owner.Browser,"/owner/models/select",new(){["version"]=id},"/owner/models");
    private async Task<string> Lease(Customer owner,Customer c,string product="auto-swing"){
        Assert.Equal(HttpStatusCode.Redirect,(await TestServer.Form(owner.Browser,"/owner/grants",new(){["email"]=c.Email,["productKey"]=product,["days"]="1",["packageSha256"]=Package,["version"]="model-test"},"/owner")).StatusCode);
        var response=await c.Send("lease","/api/leases",new LeaseRequest(c.DeviceId,product,Package));
        Assert.Equal(HttpStatusCode.OK,response.StatusCode);return (await response.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("token").GetString()!;
    }
    [Fact]
    public async Task Owner_selects_and_licensed_device_receives_signed_assignment_not_a_run_lease(){
        using var owner=new Customer(server);await owner.Create(true);var b=await Stage(owner);
        using var c=new Customer(server);await c.Create();await c.Register();await c.Activate();
        Assert.Equal(HttpStatusCode.Redirect,(await Select(owner,b.Id)).StatusCode);
        var token=await Lease(owner,c);var request=new ModelAssignmentRequest("auto-swing","default",c.DeviceId,DeviceProof.Digest(token),Guid.NewGuid());
        var proof=await c.Proof("model-assignment",request);var response=await c.Api.PostAsJsonAsync("/api/models/assignment",proof);
        Assert.Equal(HttpStatusCode.OK,response.StatusCode);Assert.True(response.Headers.CacheControl?.NoStore);
        var jwt=(await response.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("token").GetString()!;
        var parts=jwt.Split('.');var header=JsonDocument.Parse(Microsoft.IdentityModel.Tokens.Base64UrlEncoder.DecodeBytes(parts[0])).RootElement;
        var body=JsonDocument.Parse(Microsoft.IdentityModel.Tokens.Base64UrlEncoder.DecodeBytes(parts[1])).RootElement;
        Assert.Equal("apollo-model+jwt",header.GetProperty("typ").GetString());Assert.Equal("apollo-model-cache",body.GetProperty("aud").GetString());
        Assert.Equal(request.Nonce.ToString(),body.GetProperty("nonce").GetString());Assert.Equal(b.Id,body.GetProperty("bundle").GetProperty("id").GetString());
        using var key=ECDsa.Create();key.ImportFromPem(await File.ReadAllTextAsync(Path.Combine(server.Root,"lease.pem")));
        Assert.True(key.VerifyData(Encoding.ASCII.GetBytes(parts[0]+"."+parts[1]),Microsoft.IdentityModel.Tokens.Base64UrlEncoder.DecodeBytes(parts[2]),HashAlgorithmName.SHA256,DSASignatureFormat.IeeeP1363FixedFieldConcatenation));
        var contract=Environment.GetEnvironmentVariable("APOLLO_TEST_CONTRACT_PATH");
        if(!string.IsNullOrEmpty(contract)){
            var folder=Path.GetDirectoryName(contract)!;Directory.CreateDirectory(folder);
            await File.WriteAllTextAsync(Path.Combine(folder,"model-contract.json"),JsonSerializer.Serialize(new{token=jwt,spki=Convert.ToBase64String(key.ExportSubjectPublicKeyInfo()),
                issuer="https://localhost/",device=c.DeviceId,deviceKey=DeviceProof.KeyId(c.Key.ExportSubjectPublicKeyInfo()),nonce=request.Nonce,utc=server.Clock.Now.ToUnixTimeSeconds()}));
        }
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Api.PostAsJsonAsync("/api/models/assignment",proof)).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden,(await c.Send("model-assignment","/api/models/assignment",request with{Product="aim-engine"})).StatusCode);
        await server.WithDb(async db=>{Assert.Equal(1,await db.RunLeases.CountAsync());Assert.Equal(1,await db.Entitlements.CountAsync());});
    }
    [Fact]
    public async Task Ciphertext_download_is_inventory_only_and_range_capable(){
        using var owner=new Customer(server);await owner.Create(true);var b=await Stage(owner);using var browser=server.Browser();
        var file=b.Files.Single(x=>x.Name==b.Container);var url=$"/api/models/files/{b.Id}/{b.Container}";
        var response=await browser.GetAsync(url);Assert.Equal(HttpStatusCode.OK,response.StatusCode);
        Assert.Equal(file.Sha256,Convert.ToHexStringLower(SHA256.HashData(await response.Content.ReadAsByteArrayAsync())));
        using var request=new HttpRequestMessage(HttpMethod.Get,url);request.Headers.Range=new(0,7);
        var range=await browser.SendAsync(request);Assert.Equal(HttpStatusCode.PartialContent,range.StatusCode);Assert.Equal("APENNX01",await range.Content.ReadAsStringAsync());
        Assert.Equal(HttpStatusCode.NotFound,(await browser.GetAsync($"/api/models/files/{b.Id}/bundle.json")).StatusCode);
        Assert.Equal(HttpStatusCode.NotFound,(await browser.GetAsync($"/api/models/files/{b.Id}/private.dpapi")).StatusCode);
        Assert.Equal(HttpStatusCode.MethodNotAllowed,(await browser.PostAsync(url,new StringContent("x"))).StatusCode);
    }
    [Fact]
    public async Task Selection_checks_owner_csrf_registration_and_preserves_previous_on_corruption(){
        using var owner=new Customer(server);await owner.Create(true);var b=await Stage(owner);
        Assert.Equal(HttpStatusCode.Redirect,(await Select(owner,b.Id)).StatusCode);
        var previous=await File.ReadAllTextAsync(Path.Combine(Root,"assignments.json"));var next=await Stage(owner,"mlb-v2");
        var path=Path.Combine(Root,"versions",next.Id,next.Container);var bytes=await File.ReadAllBytesAsync(path);bytes[^1]^=1;await File.WriteAllBytesAsync(path,bytes);
        Assert.Equal(HttpStatusCode.ServiceUnavailable,(await Select(owner,next.Id)).StatusCode);
        Assert.Equal(previous,await File.ReadAllTextAsync(Path.Combine(Root,"assignments.json")));
        await File.WriteAllBytesAsync(path,new byte[1]);
        var page=await owner.Browser.GetAsync("/owner/models");Assert.Equal(HttpStatusCode.OK,page.StatusCode);
        Assert.Contains("staged versions are unavailable",await page.Content.ReadAsStringAsync());
        Assert.Equal(HttpStatusCode.BadRequest,(await owner.Browser.PostAsync("/owner/models/select",new FormUrlEncodedContent(new Dictionary<string,string>{{"version",b.Id}}))).StatusCode);
        using var c=new Customer(server);await c.Create();Assert.Equal(HttpStatusCode.Forbidden,(await c.Browser.GetAsync("/owner/models")).StatusCode);
        await server.WithDb(async db=>{(await db.ProtectedModels.SingleAsync(x=>x.Id==Guid.Parse(b.KeyId))).RevokedAt=server.Clock.Now;await db.SaveChangesAsync();});
        Assert.Equal(HttpStatusCode.Conflict,(await Select(owner,b.Id)).StatusCode);
    }
    [Theory]
    [InlineData("entitlement")][InlineData("device")][InlineData("lease")][InlineData("model")]
    public async Task Previously_valid_assignment_request_still_obeys_current_revocation(string kind){
        using var owner=new Customer(server);await owner.Create(true);var b=await Stage(owner);await Select(owner,b.Id);
        using var c=new Customer(server);await c.Create();await c.Register();await c.Activate();var token=await Lease(owner,c);
        var request=new ModelAssignmentRequest("auto-swing","default",c.DeviceId,DeviceProof.Digest(token),Guid.NewGuid());
        Assert.Equal(HttpStatusCode.OK,(await c.Send("model-assignment","/api/models/assignment",request)).StatusCode);
        await server.WithDb(async db=>{switch(kind){
            case "entitlement":(await db.Entitlements.SingleAsync()).RevokedAt=server.Clock.Now;break;
            case "device":(await db.DeviceRegistrations.SingleAsync()).RevokedAt=server.Clock.Now;break;
            case "lease":(await db.RunLeases.SingleAsync()).RevokedAt=server.Clock.Now;break;
            case "model":(await db.ProtectedModels.SingleAsync()).RevokedAt=server.Clock.Now;break;
        }await db.SaveChangesAsync();});
        Assert.Equal(kind=="model"?HttpStatusCode.Conflict:HttpStatusCode.Forbidden,(await c.Send("model-assignment","/api/models/assignment",request with{Nonce=Guid.NewGuid()})).StatusCode);
    }
}
