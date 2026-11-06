using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using Apollo.Server.Configuration;
using Apollo.Server.Data;
using Apollo.Server.Diagnostics;
using Apollo.Server.Security;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Options;

namespace Apollo.Server.Licensing;

public sealed record ModelFile(string Name,string Sha256,long Bytes);
public sealed record ModelBundle(int Schema,string Id,string Product,string Target,string Version,string MinimumClient,
    string KeyId,string Manifest,string Container,ModelFile[] Files,Dictionary<string,string> Calibrations,string? DisplayName=null);
public sealed record ModelGame(string Target,string Name);
public sealed record ModelAssignmentRequest(string Product,string Target,Guid DeviceId,string LeaseDigest,Guid Nonce);

// Ciphertext/public inference metadata only. No keys, arbitrary paths, uploads,
// scripts, directory listing or network URLs are accepted by this inventory.
public sealed class ModelDelivery(IOptions<ServerStorageOptions> storage,ApolloDbContext db,
    ModelKeys keys,DeviceProof proof,LeaseSigner signer,SecurityOptions security,TimeProvider clock)
{
    private static readonly SemaphoreSlim Changes=new(1,1);
    private static readonly JsonSerializerOptions Json=new(DeviceProof.Json){MaxDepth=12};
    public List<string> UnavailableVersions {get;}=[];
    public string Root=>Path.Combine(storage.Value.ArtifactRoot,"model-delivery");
    public static bool Name(string? value)=>value is {Length: >0 and <=100} && Regex.IsMatch(value,"^[a-z0-9][a-z0-9._-]*$",RegexOptions.CultureInvariant) && !value.Contains("..");
    private static void PlainPath(string path)
    {
        for(var current=new FileInfo(path) as FileSystemInfo;current is not null;current=Directory.GetParent(current.FullName))
            if(current.Exists && (current.Attributes&FileAttributes.ReparsePoint)!=0)throw new ApiFault(503,"model_storage_redirected");
    }
    private string Location(params string[] parts)
    {
        if(parts.Any(x=>!Name(x)))throw new ApiFault(400,"invalid_model_path");
        var path=Path.Combine(new[]{Root}.Concat(parts).ToArray());PlainPath(path);return path;
    }
    public ModelBundle Read(string id,bool verifyFiles=false)
    {
        var path=Location("versions",id,"bundle.json");
        if(!File.Exists(path))throw new ApiFault(404,"model_version_unavailable");
        if(new FileInfo(path).Length>32768)throw new ApiFault(503,"invalid_model_bundle");
        var b=JsonSerializer.Deserialize<ModelBundle>(File.ReadAllText(path),Json) ?? throw new ApiFault(503,"invalid_model_bundle");
        if(b.Schema!=1 || b.Id!=id || !PaidProducts.All.ContainsKey(b.Product??"") || !Name(b.Target) || !Name(b.Version) ||
           b.DisplayName is not null && (string.IsNullOrWhiteSpace(b.DisplayName)||b.DisplayName.Length>80||b.DisplayName.Any(char.IsControl)) ||
           !Version.TryParse(b.MinimumClient,out _) || !Guid.TryParseExact(b.KeyId,"N",out var key) || key==Guid.Empty ||
           !Name(b.Manifest)||!b.Manifest.EndsWith(".json")||!Name(b.Container)||!b.Container.EndsWith(".ennx")||
           b.Files is not {Length: >=2 and <=16} || b.Files.Any(x=>x is null || !Name(x.Name)||!DeviceProof.IsDigest(x.Sha256)||x.Bytes<=0||x.Bytes>256L*1024*1024||
               !(x.Name.EndsWith(".json")||x.Name.EndsWith(".ennx"))||x.Name=="bundle.json") ||
           b.Files.Select(x=>x.Name).Distinct(StringComparer.OrdinalIgnoreCase).Count()!=b.Files.Length || b.Files.Sum(x=>x.Bytes)>512L*1024*1024 ||
           !b.Files.Any(x=>x.Name==b.Manifest)||!b.Files.Any(x=>x.Name==b.Container)||
           b.Files.Any(x=>x.Name.EndsWith(".json")&&x.Bytes>65536)||
           b.Files.Count(x=>x.Name.EndsWith(".ennx"))!=1||b.Calibrations is null||b.Calibrations.Count>12||
           b.Calibrations.Any(x=>!Name(x.Key)||!b.Files.Any(f=>f.Name==x.Value&&f.Name.EndsWith(".json"))))throw new ApiFault(503,"invalid_model_bundle");
        foreach(var f in b.Files){var file=Location("versions",id,f.Name);
            if(!File.Exists(file)||new FileInfo(file).Length!=f.Bytes)throw new ApiFault(503,"model_file_unavailable");
            if(verifyFiles){using var stream=File.OpenRead(file);if(Convert.ToHexStringLower(SHA256.HashData(stream))!=f.Sha256)throw new ApiFault(503,"model_file_corrupt");}}
        using var manifest=JsonDocument.Parse(File.ReadAllBytes(Location("versions",id,b.Manifest)));
        if(manifest.RootElement.GetProperty("model").GetString()!=Path.ChangeExtension(b.Container,".onnx"))throw new ApiFault(503,"invalid_model_manifest");
        using(var stream=new BinaryReader(File.OpenRead(Location("versions",id,b.Container)))){
            if(System.Text.Encoding.ASCII.GetString(stream.ReadBytes(8))!="APENNX01")throw new ApiFault(503,"invalid_model_container");
            var length=stream.ReadUInt32();if(length is 0 or >16384)throw new ApiFault(503,"invalid_model_container");
            using var header=JsonDocument.Parse(stream.ReadBytes((int)length));var h=header.RootElement;
            if(h.GetProperty("version").GetInt32()!=1||h.GetProperty("keyId").GetString()!=b.KeyId||h.GetProperty("product").GetString()!=b.Product||
               h.GetProperty("kind").GetString()!="onnx"||h.GetProperty("sha256").GetString()!=manifest.RootElement.GetProperty("sha256").GetString())throw new ApiFault(503,"invalid_model_container");
        }
        var manifestHash=b.Files.Single(x=>x.Name==b.Manifest).Sha256;
        foreach(var file in b.Calibrations.Values){
            using var calibration=JsonDocument.Parse(File.ReadAllBytes(Location("versions",id,file)));var c=calibration.RootElement;
            if(c.GetProperty("schema").GetString()!="apollo.swing-contact/1"||c.GetProperty("model_sha256").GetString()!=manifestHash||
               c.TryGetProperty("default_timing_adjustment_ms",out var timing)&&(!timing.TryGetInt32(out var value)||value is < -350 or >350))throw new ApiFault(503,"invalid_model_calibration");
        }
        return b;
    }
    public Dictionary<string,string> Assignments()
    {
        var path=Location("assignments.json");if(!File.Exists(path))return new();
        if(new FileInfo(path).Length>32768)throw new ApiFault(503,"invalid_model_assignments");
        return JsonSerializer.Deserialize<Dictionary<string,string>>(File.ReadAllText(path),Json) ?? throw new ApiFault(503,"invalid_model_assignments");
    }
    public IReadOnlyList<ModelBundle> Versions()
    {
        var path=Location("versions");if(!Directory.Exists(path))return [];
        var versions=new List<ModelBundle>();UnavailableVersions.Clear();
        foreach(var id in Directory.EnumerateDirectories(path).Select(Path.GetFileName).Where(x=>Name(x))){
            try{versions.Add(Read(id!));}
            catch(Exception e) when(e is ApiFault or JsonException or IOException or InvalidOperationException or KeyNotFoundException){UnavailableVersions.Add(id!);}
        }
        return versions.OrderBy(x=>x.Product).ThenBy(x=>x.Target).ThenBy(x=>x.Version).ToArray();
    }
    private async Task Registered(ModelBundle b)
    {
        var container=b.Files.Single(x=>x.Name==b.Container);var manifest=b.Files.Single(x=>x.Name==b.Manifest);
        var model=await db.ProtectedModels.Include(x=>x.Product).SingleOrDefaultAsync(x=>x.Id==Guid.ParseExact(b.KeyId,"N")&&x.RevokedAt==null);
        if(model is null||!model.Product.IsActive||model.Product.Key!=b.Product||model.ContainerSha256!=container.Sha256||
           !(JsonSerializer.Deserialize<string[]>(model.ManifestHashesJson)??[]).Contains(manifest.Sha256))throw new ApiFault(409,"model_registration_required");
    }
    // Discovery is metadata only. Resolving/decrypting any selected model still
    // requires the matching script's current device-bound run lease.
    public async Task<object> Games(HttpContext http,string clientVersion)
    {
        if(!Version.TryParse(clientVersion,out var client))throw new ApiFault(400,"invalid_client_version");
        var games=new List<ModelGame>();
        var assigned=Assignments().Where(x=>x.Key.StartsWith("aim-engine/",StringComparison.Ordinal)).ToArray();
        if(assigned.Length>64)throw new ApiFault(503,"model_catalog_too_large");
        foreach(var item in assigned){
            try{
                var b=Read(item.Value);
                if(b.Product!="aim-engine"||b.Target=="default"||item.Key!=b.Product+"/"+b.Target||Version.Parse(b.MinimumClient)>client)continue;
                await Registered(b);games.Add(new(b.Target,b.DisplayName??b.Target));
            }catch(Exception e) when(e is ApiFault or JsonException or IOException or InvalidOperationException or KeyNotFoundException){
                // A broken/unregistered game must not hide other working games.
            }
        }
        http.Response.Headers.CacheControl="no-store";
        return new{games=games.OrderBy(x=>x.Name,StringComparer.OrdinalIgnoreCase).ThenBy(x=>x.Target).ToArray()};
    }
    public async Task Select(string id,Guid owner)
    {
        await Changes.WaitAsync();try{
            var b=Read(id,true);await Registered(b);var values=Assignments();values[b.Product+"/"+b.Target]=id;
            Directory.CreateDirectory(Root);var path=Location("assignments.json");var temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
            // Record the owner-authorized selection before atomic activation.
            // A failed rename leaves the previous assignment intact; the audit
            // describes the requested selection rather than claiming a client load.
            db.AdminAuditEvents.Add(new(){ActorAccountId=owner,Action="model.assignment.select",SubjectType="model-bundle",SubjectId=id,OccurredAt=clock.GetUtcNow()});
            await db.SaveChangesAsync();
            try{await File.WriteAllTextAsync(temp,JsonSerializer.Serialize(values,Json));File.Move(temp,path,true);}finally{if(File.Exists(temp))File.Delete(temp);}
        }finally{Changes.Release();}
    }
    public Task<object> Resolve(HttpContext http,SignedOperation operation)=>proof.Execute<object>(http,"model-assignment",operation,async account=>{
        ProfilePolicy.RequireAcceptance(account);var r=DeviceProof.Read<ModelAssignmentRequest>(operation.Payload);
        if(!Name(r.Target)||r.Nonce==Guid.Empty)throw new ApiFault(400,"invalid_model_request");
        var lease=await keys.RequireLicense(http,account.Id,r.Product,r.DeviceId,r.LeaseDigest);
        if(!Assignments().TryGetValue(r.Product+"/"+r.Target,out var id))throw new ApiFault(404,"model_not_assigned");
        var b=Read(id);if(b.Product!=r.Product||b.Target!=r.Target)throw new ApiFault(503,"model_assignment_mismatch");await Registered(b);
        http.Response.Headers.CacheControl="no-store";
        return new{token=signer.SignModel(account.Id,r.DeviceId,DeviceProof.KeyClaim(http.User),r.Nonce,b,clock.GetUtcNow(),lease.ExpiresAt,security.Issuer)};
    });
    public string Download(string id,string name)
    {
        var b=Read(id);if(!b.Files.Any(x=>x.Name==name))throw new ApiFault(404,"model_file_unavailable");
        return Location("versions",id,name);
    }
}
