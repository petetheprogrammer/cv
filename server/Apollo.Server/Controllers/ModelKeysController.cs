using System.Security.Claims;
using System.Text.Json;
using Apollo.Server.Data;
using Apollo.Server.Licensing;
using Apollo.Server.Security;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.EntityFrameworkCore;

namespace Apollo.Server.Controllers;

[Authorize, EnableRateLimiting("browser")]
public sealed class ModelKeysController(ApolloDbContext db, ModelKeys keys, PublicHosting hosting, TimeProvider clock,ModelDelivery delivery) : Controller
{
    private async Task<Guid> Owner()
    {
        if (PublicHosting.IsIngress(HttpContext)) throw new ApiFault(404, "not_found");
        if (!Guid.TryParse(User.FindFirstValue(ClaimTypes.NameIdentifier), out var id)) throw new ApiFault(401, "sign_in_required");
        if (!await db.Accounts.AnyAsync(x => x.Id == id && x.DisabledAt == null && x.Role == AccountRole.Owner))
            throw new ApiFault(403, "owner_required");
        if (hosting.RequireOwnerMfa && (!User.HasClaim("amr", "mfa") || !await db.Users.AnyAsync(x => x.Id == id && x.TwoFactorEnabled)))
            throw new ApiFault(403, "owner_mfa_required");
        return id;
    }

    // This is public encryption material, never a decryption or lease signing key.
    [AllowAnonymous, HttpGet("/account/model-import-key")]
    public IActionResult ImportKey() => Json(new { schema = 1, algorithm = "RSA-OAEP-256", spki = keys.ImportPublicKey() });

    [HttpGet("/owner/models")]
    public async Task<IActionResult> Index()
    {
        await Owner();
        ViewData["ModelBundles"]=delivery.Versions();ViewData["ModelAssignments"]=delivery.Assignments();
        ViewData["UnavailableModelVersions"]=delivery.UnavailableVersions;
        return View(await db.ProtectedModels.AsNoTracking().Include(x => x.Product).OrderByDescending(x => x.CreatedAt).Take(500).ToListAsync());
    }

    [AllowAnonymous, HttpGet("/api/models/files/{version}/{name}"), HttpHead("/api/models/files/{version}/{name}")]
    public IActionResult Download(string version,string name)
    {
        // Only inventory-listed public metadata and encrypted weights are served.
        Response.Headers.CacheControl="public, max-age=3600";
        return PhysicalFile(delivery.Download(version,name),"application/octet-stream",enableRangeProcessing:true);
    }

    [HttpPost("/owner/models/select"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Select(string version)
    {
        var owner=await Owner();await delivery.Select(version,owner);return Redirect("/owner/models");
    }

    [HttpPost("/owner/models/import"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Import(string registration)
    {
        var owner = await Owner();
        if (registration is not { Length: > 0 and <= 90000 }) throw new ApiFault(400, "invalid_model_registration");
        var records = JsonSerializer.Deserialize<ModelKeyImport[]>(registration, new JsonSerializerOptions(JsonSerializerDefaults.Web) {
            UnmappedMemberHandling = System.Text.Json.Serialization.JsonUnmappedMemberHandling.Disallow });
        if (records is not { Length: > 0 and <= 64 } || records.Any(x => x is null) || records.Select(x => x.KeyId).Distinct().Count() != records.Length)
            throw new ApiFault(400, "invalid_model_registration");
        await using var transaction = await db.Database.BeginTransactionAsync(System.Data.IsolationLevel.Serializable);
        foreach (var record in records) await keys.Register(record, owner);
        await transaction.CommitAsync();
        return Redirect("/owner/models");
    }

    [HttpPost("/owner/models/{id:guid}/revoke"), ValidateAntiForgeryToken]
    public async Task<IActionResult> Revoke(Guid id)
    {
        var owner = await Owner();
        var model = await db.ProtectedModels.SingleOrDefaultAsync(x => x.Id == id);
        if (model is null) return NotFound();
        if (model.RevokedAt is null) {
            model.RevokedAt = clock.GetUtcNow();
            db.AdminAuditEvents.Add(new() { ActorAccountId = owner, Action = "model.revoke", SubjectType = "model", SubjectId = id.ToString(), OccurredAt = clock.GetUtcNow() });
            await db.SaveChangesAsync();
        }
        return Redirect("/owner/models");
    }
}
