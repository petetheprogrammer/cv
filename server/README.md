# Apollo backend

The MLB settings menu now uses a separate signed, device-bound UI authorization
at `/api/menus/authorize`. It requires an active Auto Swing entitlement and PC
assignment; it is not an execution lease. See
[the menu contract and limitations](../docs/commercial-package-boundary.md#licensed-mlb-menu).

ASP.NET Core 10 / PostgreSQL, retaining the C++/Qt and Python desktop. This is an
owner-granted licensing/support **staging milestone**, not a public paid launch.

New source preparation: [manual keys and public HTTPS](../docs/public-licensing-hosting.md)
adds one-use redemption, owner key management, email verification/recovery, owner
authenticator protection and guarded public ingress. This version is deployed
privately with Resend mail enabled and a verified controlled restart. Real inbox
delivery, owner MFA, off-PC backups and external/native HTTPS acceptance remain
unfinished. The owner
chose to defer second-PC backup setup. No public licensing route was added.
The simplified-account UI/atomic key-activation revision at `8832ab9` is now
installed on the hosting PC with its matching private backend. The owner approved
the guarded upgrade; original records, configuration, keys and desktop settings
were preserved. This local installation is not a public rollout or CI promotion.

Implemented: ASP.NET Identity + OpenIddict browser/PKCE sign-in, device-key proof
of possession, one active PC, self-service transfer, signed expiring Auto Swing
leases, owner test grants/revocation, consented technical profiles, customer
tickets, owner-only support dashboard, deletion/retention, regression CI and
manual promotion preparation. Migrations preserve the original tables.

Prepared but disabled by default: [SleetVision subscriber Discord](../docs/discord-community.md),
browser account linking and a durable shared-Subscriber-role worker. Active paid
subscriptions or redeemed manual keys qualify; owner test grants do not. Payment integration,
Discord configuration and live acceptance remain separate unfinished steps.

Review fixes replace the insecure Python filename/hash paywall with signed,
native-only commercial package verification and a fail-closed execution boundary.
The native Auto Swing engine is NOT shipped: commercial execution and customer
promotion remain blocked. Editable owner prototypes are excluded from release
bundles, not magically protected from copying. Current technical-profile policy
apollo-profile/2 acceptance is required for activation and every new lease;
withdrawal preserves only already-issued leases until their original expiry.

The desktop signed-manifest updater and a separate loopback-only private update
origin are now implemented/tested locally. The owner-restricted update staging
service and HTTPS route are installed; the isolated authenticated native Access
fixture passed previously. Real customer installer acceptance remains unfinished;
Windows publisher signing is deferred by owner choice (private unsigned tests
only). See [private update staging](../docs/update-host-staging.md).

Not implemented: billing/Stripe webhooks, private paid-package delivery, signed
marketplace, compiled protection of paid Python logic, live verification of email /
password recovery / owner MFA, public domain/TLS deployment,
off-machine backups or remote support/control. Those remain
release blockers; do not expose this staging service to customers yet.

## Start here

The owner dashboard links **Users & accounts** at `/owner/users`: search by email
or account ID, then open an account for licenses, PCs and support tickets. Users
without reports are included. Passwords are one-way hashed and cannot be viewed;
the directory never exposes hashes or sign-in secrets. Customers use the existing
verified-email password-reset flow, not an owner-visible password. Directory access
requires the current Owner role, is audited and remains blocked on public ingress.
The directory backend (`43faf9f`) is installed privately with a restore-verified
upgrade and controlled restart; the desktop bundle did not change for this feature.

Account creation uses a compact technical-profile disclosure and one unchecked
acceptance checkbox, then signs in automatically. Existing accounts accept an
updated/withdrawn policy explicitly during native browser sign-in. Already accepted
users do not get repeated prompts. Discord/download notices do not silently
authorize collection; withdrawal/deletion remain available under
**Account / Support → Privacy & device details** in the revised UI. Everyday use
is sign in, then **Put your license key here → Use license key**. Server validation
and device assignment happen together; no separate Activate PC button is needed.
Account status refreshes every 30 minutes, but that display never substitutes for
short-lived signed execution leases. See the deployment guide for exact behavior.

- [Setup, test-account walkthrough, CI, deployment and recovery](../docs/backend-operations.md)
- [SleetVision Windows tunnel host (no public routes)](../docs/cloudflare-tunnel-host.md)
- [Existing staging recovery and service handoff](../docs/licensing-staging-recovery.md)
- [Exact diagnostic data and retention policy](../docs/technical-profile-policy.md)
- [Baseline, commands and verification results](../docs/backend-verification.md)
- [Subscriber Discord setup and permissions](../docs/discord-community.md)

Run tests from the repository root, without production connection settings:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1
```

This creates a uniquely named local PostgreSQL cluster on an ephemeral port,
creates/drops disposable databases, and stops that cluster when finished. It
never uses the existing port-5432 cluster or port-5078 server.

New isolated staging, with a separate port/database/state directory:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/New-Staging.ps1 -Root D:\ApolloLicensingStaging
```

The directory must not already exist. Configuration/private keys inherit an ACL
limited to the current Windows account and SYSTEM. PostgreSQL binds only
127.0.0.1:15432; configured HTTPS is localhost:7443. Nothing trusts the generated
certificate automatically, changes firewall rules, or installs a service.

For an existing deployment, `scripts/Install-StagingServices.ps1` validates and
installs separate least-privilege automatic database/backend services without
recreating data or keys. The hosting PC now uses these services and desktop
Admin/Restart shortcuts. See the operations guide for verification/limitations;
do not run the manual launcher beside installed services.

The older Initialize-LocalServer, Start-LocalServer and published-server scripts
describe the original port-5078 foundation. They do not supply the new signing
keys/HTTPS/Identity initialization. Do not overwrite the old running deployment.
Publish to a new versioned directory with Publish-Server.ps1 -OutputPath and use
explicit protected configuration, as described in the operations guide.

## Key configuration

APOLLO_SERVER_CONFIG points to an absolute protected JSON file. Environment
variables can override it. Required settings: ConnectionStrings:Apollo,
Storage:ArtifactRoot, Security:Issuer (HTTPS with trailing slash), distinct
signing/encryption PFX files and a P-256 Security:LeaseKeyPath. Cookie-protection
keys are persisted beside the encryption certificate and encrypted with that
certificate. Never regenerate these keys on each startup.

Run Apollo.Server.exe --initialize deliberately to apply migrations and upsert
the public native client/product. Optional Bootstrap__OwnerEmail and
Bootstrap__OwnerPassword provision an owner; remove them afterward. Normal
startup does not migrate or create an administrator. EF design-time migrations
require APOLLO_MIGRATION_CONNECTION; its default deliberately points at an
unusable local port rather than a customer database.

/health/live checks process liveness; /health/ready checks storage presence,
database connectivity and pending migrations. Support endpoints enforce account
ownership; dashboard/grants require the database Owner role. OAuth access tokens
alone cannot register/activate/transfer/lease/upload: those mutations additionally
require a payload- and token-bound, single-use P-256 challenge signature.
