using Apollo.Server.Data;
using Microsoft.AspNetCore.Authentication.Cookies;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.EntityFrameworkCore;
using Microsoft.IdentityModel.Tokens;
using OpenIddict.Abstractions;
using OpenIddict.Validation.AspNetCore;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

namespace Apollo.Server.Security;

public static class AuthenticationSetup
{
    public const string ApiScheme = OpenIddictValidationAspNetCoreDefaults.AuthenticationScheme;

    public static void AddApolloAuthentication(this WebApplicationBuilder builder, SecurityOptions config)
    {
        var certificate = X509CertificateLoader.LoadPkcs12FromFile(config.EncryptionCertificatePath, config.EncryptionCertificatePassword);
        builder.Services.AddDataProtection().SetApplicationName("Apollo.Server")
            .PersistKeysToFileSystem(new DirectoryInfo(Path.Combine(Path.GetDirectoryName(config.EncryptionCertificatePath)!, "cookie-keys")))
            .ProtectKeysWithCertificate(certificate);
        builder.Services.AddIdentity<AuthUser, IdentityRole<Guid>>(options =>
        {
            // New account passwords; the reset endpoint retains its existing 12-character minimum.
            options.Password.RequiredLength = 8;
            options.User.RequireUniqueEmail = true;
            options.Lockout.MaxFailedAccessAttempts = 5;
            options.Lockout.DefaultLockoutTimeSpan = TimeSpan.FromMinutes(15);
        }).AddEntityFrameworkStores<ApolloDbContext>().AddDefaultTokenProviders();
        builder.Services.Configure<DataProtectionTokenProviderOptions>(o => o.TokenLifespan = TimeSpan.FromHours(1));
        builder.Services.Configure<SecurityStampValidatorOptions>(o =>
        {
            o.ValidationInterval = TimeSpan.Zero;
            o.OnRefreshingPrincipal = context =>
            {
                // Preserve the time/factor of the original sign-in, not refresh time.
                if (context.NewPrincipal?.Identity is not System.Security.Claims.ClaimsIdentity identity || context.CurrentPrincipal == null) return Task.CompletedTask;
                foreach (var claim in context.CurrentPrincipal.Claims.Where(x => x.Type is "auth_time" or "amr"))
                    identity.AddClaim(claim);
                return Task.CompletedTask;
            };
        });
        builder.Services.ConfigureApplicationCookie(options =>
        {
            options.LoginPath = "/account/login";
            options.AccessDeniedPath = "/account/access-denied";
            options.Cookie.Name = "__Host-Apollo";
            options.Cookie.SecurePolicy = CookieSecurePolicy.Always;
            options.Cookie.SameSite = SameSiteMode.Lax;
            options.ExpireTimeSpan = TimeSpan.FromHours(8);
        });
        builder.Services.AddOpenIddict()
            .AddCore(options => options.UseEntityFrameworkCore().UseDbContext<ApolloDbContext>())
            .AddServer(options =>
            {
                options.SetIssuer(new Uri(config.Issuer));
                options.SetAuthorizationEndpointUris("connect/authorize")
                    .SetTokenEndpointUris("connect/token");
                options.AllowAuthorizationCodeFlow().AllowRefreshTokenFlow().RequireProofKeyForCodeExchange();
                options.SetRefreshTokenLifetime(TimeSpan.FromHours(8));
                options.SetRefreshTokenReuseLeeway(TimeSpan.Zero);
                options.DisableSlidingRefreshTokenExpiration();
                options.RegisterScopes("apollo", OpenIddictConstants.Scopes.OpenId);
                options.SetAccessTokenLifetime(TimeSpan.FromMinutes(30));
                options.SetAuthorizationCodeLifetime(TimeSpan.FromMinutes(2));
                options.AddSigningCertificate(X509CertificateLoader.LoadPkcs12FromFile(
                    config.SigningCertificatePath, config.SigningCertificatePassword));
                options.AddEncryptionCertificate(X509CertificateLoader.LoadPkcs12FromFile(
                    config.EncryptionCertificatePath, config.EncryptionCertificatePassword));
                options.UseAspNetCore().EnableAuthorizationEndpointPassthrough().EnableTokenEndpointPassthrough();
            })
            .AddValidation(options =>
            {
                options.UseLocalServer();
                options.UseAspNetCore();
                options.EnableTokenEntryValidation();
            });
        builder.Services.AddAuthorization(options =>
            options.AddPolicy("Api", policy => policy.AddAuthenticationSchemes(ApiScheme).RequireAuthenticatedUser()));
    }

    public static async Task InitializeAsync(IServiceProvider services, IConfiguration configuration)
    {
        using var scope = services.CreateScope();
        var db = scope.ServiceProvider.GetRequiredService<ApolloDbContext>();
        await db.Database.MigrateAsync();
        var manager = scope.ServiceProvider.GetRequiredService<IOpenIddictApplicationManager>();
        var desktop = new OpenIddictApplicationDescriptor
            {
                ClientId = "apollo-desktop",
                ClientType = OpenIddictConstants.ClientTypes.Public,
                ConsentType = OpenIddictConstants.ConsentTypes.Implicit,
                DisplayName = "Apollo desktop",
                RedirectUris = { new Uri("http://127.0.0.1:52891/callback") },
                Permissions =
                {
                    OpenIddictConstants.Permissions.Endpoints.Authorization,
                    OpenIddictConstants.Permissions.Endpoints.Token,
                    OpenIddictConstants.Permissions.GrantTypes.AuthorizationCode,
                    OpenIddictConstants.Permissions.GrantTypes.RefreshToken,
                    OpenIddictConstants.Permissions.ResponseTypes.Code,
                    OpenIddictConstants.Permissions.Prefixes.Scope + "apollo"
                },
                Requirements = { OpenIddictConstants.Requirements.Features.ProofKeyForCodeExchange }
            };
        var existingDesktop = await manager.FindByClientIdAsync("apollo-desktop");
        if (existingDesktop is null) await manager.CreateAsync(desktop);
        else await manager.UpdateAsync(existingDesktop, desktop);
        foreach (var product in Apollo.Server.Licensing.PaidProducts.All)
            if (!await db.Products.AnyAsync(x => x.Key == product.Key))
                db.Products.Add(new Product { Key = product.Key, DisplayName = product.Value });

        // Explicit operator provisioning only. Public registration cannot choose a role.
        var email = configuration["Bootstrap:OwnerEmail"];
        var password = configuration["Bootstrap:OwnerPassword"];
        if (!string.IsNullOrWhiteSpace(email) && !string.IsNullOrWhiteSpace(password))
        {
            var users = scope.ServiceProvider.GetRequiredService<UserManager<AuthUser>>();
            var user = await users.FindByEmailAsync(email);
            if (user is null)
            {
                user = new AuthUser { Id = Guid.NewGuid(), UserName = email, Email = email };
                var result = await users.CreateAsync(user, password);
                if (!result.Succeeded) throw new InvalidOperationException("Owner provisioning failed: " + string.Join(",", result.Errors.Select(x => x.Code)));
            }
            var account = await db.Accounts.SingleOrDefaultAsync(x => x.Id == user.Id);
            if (account is null)
            {
                account = new Account { Id = user.Id, Subject = user.Id.ToString(), Email = email };
                db.Accounts.Add(account);
            }
            account.Role = AccountRole.Owner;
        }
        await db.SaveChangesAsync();
    }
}
