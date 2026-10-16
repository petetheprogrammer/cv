# Public licensing preparation and manual access keys

## Account forms update (prepared for host deployment)

October 16 signup adjustment (local, not deployed): new accounts accept passwords
of at least **8 characters**, with the existing uppercase, lowercase, digit and
symbol requirements. Both confirmation inputs, help text and server validation
agree. Existing password hashes, security stamps, sessions and licenses require
no update or forced reset. Password resets retain their existing 12-character
minimum. No database migration or desktop update is needed. This change is live
on the primary backend as of October 16, 2026, 2:12 PM EDT, from tested commit
`bc3cb22597502ab11a1de931c11b40085a5a15ef`.

Local validation for this adjustment: Release build succeeded and all 56 selected
account-form, account-security and security tests passed with no skips on an
isolated PostgreSQL cluster. Coverage includes rejection at seven characters,
acceptance at eight, retained complexity/email verification, existing password
hash/security-stamp and session preservation, and the unchanged reset minimum.
The test project's existing Pkcs/Xml 10.0.11 transitive packages produced NuGet
security advisories; dependency lock files were not changed in this adjustment.
The later complete local run `261016174828-272e1c` passed all 21 Windows stages:
2,015 Python tests (five optional skips), 87 CTests and 271 backend tests with
no backend skips. It also passed native licensing contracts, schema validation,
isolated update/restart and exact backend packaging. An earlier run stopped on
a Control Room loopback `WinError 10053`; all 36 focused Control Room checks and
the complete fresh rerun subsequently passed. Linux was not tested.

The owner explicitly authorized local verification and deployment without
Actions. PROX used the existing Chrome Remote Desktop connection for a one-time
host operation. The private transfer and exact backend archive were hash-checked;
a fresh protected backup was restored into isolated PostgreSQL and all 31 table
snapshots matched before switching only `ApolloLicensingStaging`. Schema, protected
configuration and signing material were preserved. Database, Cloudflared and
both update services retained their processes. Local health, ingress denial and
lease-authority checks passed. PROX independently observed HTTP 200 and both
signup inputs at `minlength="8"`; the normal host heartbeat then reported the
new commit healthy, unpaused, with no pending operation or failure.

The source is retained on `releases/local-backend-password-bc3cb22`; this operation
did not merge main, start an Actions job, publish a desktop update, or alter the
installed agent's approval rules. The normal agent still needs its existing
Actions-backed approval path. This one-time remote operation is not a permanent
replacement for that deployment workflow.

Development/builds stay on PROX or hosted CI. The new
[approved deployment workflow](backend-deployments.md) provides maintenance
windows, dated updates, pause/resume/cancel and deploy-now controls. The installed
v2 host agent remains enabled and resumes its normal reporting after maintenance.

With verified email required, a correct-password login for an unverified account
automatically requests verification mail and shows **Please verify your email**.
Verified accounts continue normal sign-in, including existing MFA requirements.
Wrong credentials, unknown accounts and lockout retain the same generic error.
Existing per-account two-minute cooldown and daily mail quota still apply. The
notice distinguishes a queued message, a recent request and unavailable delivery;
queuing does not prove inbox delivery. Manual recovery requests remain generic.

Registration requires email and password confirmation. The server validates both
pairs before creating records, including with JavaScript disabled. Email matching
uses Identity normalization; passwords must match exactly and are never echoed
back after a validation failure. Login and registration have show/hide controls
that start masked and use the same-origin `/account-forms.js` script under the
existing strict CSP. Only that exact additional asset is allowed through ingress.

Deploy the backend and its static assets together on the hosting PC. No database
migration, key rotation, issuer change, desktop rebuild or tunnel reconfiguration
is needed. Preserve the public configuration and private administration boundary;
the older private-only staging upgrade helper is not a public service updater.
Source changes alone do not change `api.sleetvision.com`.

PROX validation: Release build passed without warnings; all 183 backend tests
passed with no skips, including the actual Windows Qt/CNG sign-in test and real
Chromium form tests with and without JavaScript. The isolated backup/restore
roundtrip passed. Tests use synthetic accounts and never send real mail. Live
provider delivery and this version's host deployment are not claimed by those tests.

## Live public testing status - October 8, 2026

`https://api.sleetvision.com/` is now connected through the existing tunnel for
owner-authorized production testing. Start browser account access at
`https://api.sleetvision.com/account/login`; the root intentionally returns 404.
The owner dashboard remains at `https://localhost:7443/owner`, never the public
hostname. PostgreSQL and both backend sockets remain loopback-only. The existing
private PROX relay remains unchanged pending successful native public acceptance.

Backend binary revision: `59eb98f58d222063673f5c8daf4fabdad427ed6a`.
Transition tooling revision: `cde924c1e889b0855de47c8d7447e603ee31780b`.
Both revisions passed hosted verification before publication. A fresh host-local
backup restored all 30 source tables in isolation and passed migration/rollback
readiness checks. Original records and sign/encrypt/lease/origin-TLS keys were
preserved; no owner bootstrap or development bypass was enabled.

The owner enabled Always Use HTTPS; an external HTTP request now receives a 301
to the exact HTTPS URL. Only the API DNS record and API ingress rule were added.
The connector validates the existing localhost origin certificate using a
public-only trust file; TLS verification is not disabled. Seventeen public-edge
checks passed, plus five encoded/traversal owner-path denials. Owner/health routes
return 404, anonymous account/device requests return 401, and invalid token
exchange returns 400. Public discovery and the unchanged ES256 lease key match.
The website remains 200 and the private updater still redirects to Access.

This is not completed customer acceptance. The isolated real Qt/Chromium/native
device-registration test passed locally and in CI, but the affected PROX session
has not yet been retested against the public issuer. Rebuild that client with the
public issuer and existing pinned SPKI, keep `APOLLO_DEVELOPMENT=OFF`, and start a
fresh sign-in from Apollo. Cloudflare edge HTTPS requires no custom certificate
import on PROX. Do not remove its private relay/trust or overwrite its local
Dataset Studio work yet. See [the public client handoff](PROX-PUBLIC-LICENSING-HANDOFF.txt).

Off-PC recovery remains explicitly owner-deferred. Origin TLS renewal before
December 31, 2026, monitoring, real public native flows, and observed client-IP
chain/rate-limit acceptance remain open; spoofed-header denial does not prove
per-client rate-limit attribution. No certificate renewal or disaster-recovery
automation is claimed. Commercial native execution/customer release remains blocked.

Earlier dated entries below are historical; their private-only status and pending
email/MFA checks do not override this live testing receipt. The full customer
acceptance checklist remains applicable before admitting paying customers.

## October 8 public testing authorization

The owner explicitly authorizes `https://api.sleetvision.com/` through the
existing tunnel for production testing, without owner bypass. This supersedes
the earlier private-only preference; it does not declare paid commercial
execution ready. The owner reports successful verification/reset email delivery
and authenticator enrollment; host read-only checks confirm a verified,
MFA-enabled active owner. A host-local full backup has passed isolated restore.
Off-PC recovery is **explicitly deferred again by the owner** for this testing
rollout, is not verified, and remains a paying-customer readiness requirement.

Actual publication is separate from authorization. Until a recorded deployment
receipt and external checks exist, the hostname is a target, not a working
service. Keep the existing private PROX relay/trust until native public testing
succeeds. No router port or PostgreSQL listener is opened.

The one-time `Enable-PublicLicensing.ps1` requires an exact published candidate
and current verified backup. It constructs a protected concrete configuration,
uses the unchanged private upgrade helper *while configuration is still private*,
then separately activates the two loopback HTTPS listeners. It verifies genuine
health, issuer, unchanged lease authority, anonymous denial, owner/health denial,
spoofed forwarding denial, controlled restart and adjacent services. Its
`-CheckOnly` writes only the candidate under the protected backup; no service,
live configuration, DNS or tunnel change occurs. It does not create a public
route itself. Existing install/upgrade guards have not been relaxed.

If activation fails, restore the private config and retain the compatible
upgraded binary; the previous binary and original config remain in recovery
evidence for manual rollback. Never run destructive Down migrations. For later
public-to-public upgrades, do not reuse this one-time/private transition helper.
A dedicated reviewed public upgrade procedure is still required.

### Native sign-in diagnosis

The new Windows test drives Apollo's actual Qt OAuth/client and CNG device proof
against disposable ASP.NET/PostgreSQL, using Chromium for the browser form. It
verifies `/connect/token`, `/api/devices/challenge`, `/api/devices/register`, and
`/api/account`, then the signed-in email/device state. Synthetic credentials and
tokens remain in process memory; no customer configuration or diagnostics are
used. This is stronger than the previous C# token-exchange fixture, but does not
prove a particular PROX/customer session succeeded.

Older desktop builds show a random support reference and up to eight fixed
request-stage/HTTP/network result codes in Privacy & device details. The current
local build removes that dialog; it has no desktop diagnostics entry point.
The private owner page
`/owner/sign-in-checks` holds at most 128 matching request outcomes in memory for
20 minutes; a restart clears them. No account ID/email, IP, password, code, token,
full URL, request body or exception text is retained there. Owner access is
audited and remains blocked through public ingress. A reference grants no access.
No entry may mean TLS/callback/network failure before reaching the server.
Never infer desktop success merely from the browser's Return to Apollo page.

Build `native_signin_fixture` with at most two jobs, put Qt/MinGW on PATH, then
set `APOLLO_TEST_NATIVE_CLIENT` to its absolute path before `Test-Backend.ps1`.
Without that Windows-only helper the backend-only run explicitly skips that
check. CI requires a separate successful, non-skipped Windows run using pinned
PostgreSQL 17.11; its native fixture is never included in customer packages.

The missing `/Account/AccessDenied` destination is also handled with a real 403
page. A rejected authenticator password/code never disables MFA/lockout checks.

---

October 7, 2026. **Deployed privately, not publicly exposed.** The Resend free
account and sending-only domain are configured, and mail is enabled on the
loopback-only backend. Real mailbox verification remains a separate acceptance
step. The owner still defers connecting the
second Windows PC for backups.
Do not create a public licensing route until the acceptance checklist below is
complete. Website/update routes, live configuration, signing keys and databases
are not changed by a code push. The commercial native engine remains unshipped.

## Manual key workflow

On the upgraded private deployment, the existing owner signs in at
`https://localhost:7443/owner/keys`. Select a product and 1–366 access days, then
generate one key. The list shows account email links, product, days added, status
and the access end date for each key's grant. Details separate generation,
redemption deadline, actual redemption and access dates; all dates are UTC.
Keys contain 160 random bits. Redemption uses the SHA-256 digest and the list
shows an eight-character ending. New keys also have an encrypted copy: open
Details, then Reveal key and Copy key when the customer needs it again.
The reveal POST requires the current enabled Owner account, configured MFA and
antiforgery, is blocked on public ingress, is not cacheable and records only the
key record ID in the audit log. Plaintext is not persisted in the database,
TempData, cookies, logs or desktop settings.

The encrypted copy uses ASP.NET Data Protection with a dedicated purpose and
the key record ID, backed by the existing certificate-protected `cookie-keys`
directory. Retain that entire key ring and its encryption certificate/private
key in protected backups. A database-only restore cannot recover full keys.
Existing keys created before `RecoverableOwnerKeys` have no recoverable copy;
their hashes and redemption behavior remain valid. If an unused older key is
lost, revoke it before issuing a replacement. Redeemed customers sign back in
to their account; they do not redeem the same key again. An unused key must
still be redeemed within 90 days, and revealing it does not extend that deadline.

Deployment requires the additive `20261009185257_RecoverableOwnerKeys` migration;
see [the schema rollout notes](backend-deployments.md#recoverable-owner-key-schema-rollout).

The customer signs in, accepts the current disclosed technical-profile policy,
then uses **Account → Use license key** in Apollo, or the browser's
**Script access / redeem key** page. Browser forms require antiforgery; native
redemption additionally requires a device-key proof bound to a single-use challenge
and token. Redemption locks the account and key transactionally, including across
competing accounts. Rate limiting allows ten redemption attempts/minute/account.
Invalid, expired, revoked and already-redeemed keys get the same error.

Days begin at redemption. A subsequent key extends the latest unrevoked remaining
access for that product. Keys bind to accounts, not a fixed IP or changing PC specs.
Activation, one-active-PC/transfer policy, package signatures, device proof, policy
acceptance and signed-lease checks still apply. Redemption never starts execution,
installs a package, programs Titan or generates controller output. An HTTP response
lost after successful redemption is resolved by viewing account access, not issuing
a second grant. Revoking a key revokes its associated entitlement; separate grants
remain independent. Existing signed leases last at most their remaining 15 minutes.

Redeemed manual keys qualify for the shared Discord Subscriber role while active
and the product is enabled; owner test grants still do not. This is an explicit
owner access decision, not proof of an automated payment. Discord configuration,
linking, bot permissions and live role acceptance must separately be completed.
Do not promise paid Auto Swing execution: the protected engine is still blocked.

### Simplified account experience (installed privately)

The new desktop separates **My account** from **Support**. Browser pages show a
prominent signed-in account/email banner and Sign out rather than continuing to
advertise Sign in. The PKCE callback tells the user to return to Apollo; only the
verified desktop session displays the signed-in email. Browser login alone does
not attach to an app whose sign-in timed out. No password or license key is saved
in desktop settings.

**Put your license key here → Use license key** checks the key and links this PC
in one signed server transaction (`POST /api/keys/activate`, purpose
`redeem-activate`). Invalid keys, another-PC conflicts, stale authentication or
invalid device proof cannot consume the key or leave a partial entitlement.
Existing account licenses are checked at sign-in and the current PC is linked
without a separate activation button. A move is never automatic: when another
PC owns access, **Account** offers a contextual confirmed move,
subject to the same cooldown and old-lease wait. Lost responses are resolved by
**Check license status**, not by issuing another key.

Account/license display refreshes over bounded asynchronous HTTPS requests every
30 minutes, at sign-in, and after key/PC changes, with one-minute network retry.
There is no permanent socket or capture/USB-thread network call. This account
summary is **not execution authorization**: paid execution still needs a signed,
package/device-bound lease, renewed at most every five minutes and expiring within
15 minutes. Outages never extend a lease. Unavailable status is labeled last-known;
expired cached grants are not presented as active. Exact IP matching is not used.

The developer package/execution buttons are removed, not the protected execution
boundary. Native engine progress is tracked in `commercial-package-boundary.md`.
The current local desktop removes **Privacy & device details**. Browser privacy
controls and Device ID remain available in `/support`; existing local withdrawals
are preserved, but this desktop build has no reacceptance UI for them. Collection
permission and licensing checks are unchanged.
This revision requires both the new backend and desktop. The owner-approved
hosting-PC installation now has both at `8832ab9`, with the existing mail
configuration retained. It does not update customer copies or add public routes.
Real browser-to-desktop sign-in and key-entry acceptance remain owner checks.

## Account email and owner authenticator

ASP.NET Identity supplies confirmation/reset tokens (one-hour lifetime), authenticator
validation and one-use recovery codes. Public mode requires verified email and an
owner with an enrolled authenticator. `/account/request-email` gives identical
responses for unknown/ineligible accounts. Confirmation requires a POST: email-link
scanners cannot confirm accounts just by following links. Verification is not login;
return to Apollo and sign in again after verifying a newly registered account.

Mail uses Resend's HTTPS API, not the receive-only Cloudflare forwarding service.
Configure a free Resend account, verify **mail.sleetvision.com** as a sending domain,
and use a sender such as `accounts@mail.sleetvision.com`. Add only that provider's
DKIM/SPF/return-path records under the sending subdomain; preserve the root domain's
Cloudflare MX/SPF/DKIM and existing website/update records. Do not enable receiving,
buy a plan or replace root MX records. A sending-only, domain-scoped API key goes
into protected server configuration locally—never chat, Git or CI. Actual delivery
to the owner's mailbox must be demonstrated before enabling public mode.

### Local sender setup progress

On October 7 the owner approved adding `mail.sleetvision.com` for sending only.
Resend reports **Verified**, and the owner selected **Enforced TLS**. Only the
provider's DKIM TXT and two sending CNAME records under `mail.sleetvision.com`
were added. Root Cloudflare forwarding MX/SPF/DKIM, website and update records
were preserved. Receiving stays disabled and tracking is unconfigured. This is
not evidence of real inbox delivery or a public licensing deployment.

Create a **Sending access** API key restricted to this domain in Resend. The
local operator helper `server/scripts/Stage-AccountMail.ps1 -Root EXISTING_ROOT`
opens a masked paste-capable field; never pass the key as a command argument.
**Save and test** stores a DPAPI-encrypted pending credential in a unique folder
under the existing protected staging root, readable only by its Windows user and
SYSTEM. It sends one harmless message to the official `delivered@resend.dev`
simulation address using fixed HTTPS, no redirects and a bounded timeout. Only
HTTP status/success are recorded, never request credentials or response bodies.
The test consumes one provider quota message and does not prove mailbox delivery.

The helper does not modify live configuration, deploy binaries, restart services,
enable public hosting or regenerate keys. A reviewed private backend upgrade,
protected activation of the pending credential and actual owner verification/reset
mail acceptance remain necessary. DPAPI staging is local to the Windows account,
not portable/off-PC backup. Cancelling before Save creates no credential or mail.
`Test-AccountMailSetup.ps1` verifies 24 inert protection/preservation/rejection
checks with no network, real credentials or service access.

Private activation subsequently passed after explicit owner approval: the current
database was restored and migrated in isolation before the service upgrade. Both
health endpoints and a controlled mail-enabled restart passed. Original records,
signing keys, all non-mail settings and adjacent database/tunnel/update services
were preserved. No public hostname or route was added. The provider simulation
returned HTTP 200; actual owner verification/reset delivery is not yet claimed.

The first mail activation exposed a Windows PowerShell null-string conversion in
atomic file replacement. The backend was recovered with unchanged configuration;
the helper now uses an explicit CLR null, cleans its own temporary file, and
tests real replacement/restoration, ACL preservation and locked-target failure.
After fresh recovery verification the corrected activation succeeded. See
[verification evidence](backend-verification.md) for local and hosted results.

For explicit owner-approved private activation, publish a new candidate and run
`Backup-VerifyStaging.ps1` first. Then run `Enable-StagingMail.ps1` with the existing
`-Root`, exact `-CandidateDirectory`, matching `-VerifiedBackup`, and private
`-PendingDirectory`; use `-CheckOnly` before requesting elevation. The actual
operation calls the existing guarded upgrade, adds only `AccountMail` settings to
the protected config using atomic replacement/preserved ACL, and checks live/ready,
a controlled restart, key bytes, loopback listeners and adjacent-service PIDs.
It refuses public hosting, existing enabled mail, unexpected paths/ACLs and inherited
configuration overrides. Activation failures attempt to restore the previous mail
configuration; additive schema changes remain, never a destructive database reset.
No service can use the user-bound pending DPAPI file directly; activation decrypts
it locally into the existing protected service configuration. Keep the receipt,
recovery snapshot and pending credential outside Git and uploaded artifacts.

`AccountMail` settings: `Enabled`, `ApiKey`, `From`, `DailyLimit` (1–90, default 90).
The persisted queue serializes quota checks, throttles per account for two minutes,
and limits unique messages across a rolling day. Recipient/body/token links are
encrypted using ASP.NET Data Protection with the existing protected keys. The
background dispatcher uses idempotency keys, bounded retries, a fixed HTTPS provider
endpoint, no redirects and no request/response logging. Successful payloads are
erased; expired payloads are erased after one hour and queue rows after two days.
Provider delivery logs are separate: review the provider's retention/privacy terms.
Outages delay email; they do not withdraw diagnostics acceptance or cancel valid leases.

Before public mode, enable mail on the **private** deployment, verify the existing
owner's email, then visit `/account/authenticator`. Enter the password, add the
displayed time-based setup key to an authenticator, and verify one code. Store the
ten recovery codes away from the server. Neither setup keys nor codes belong in
chat/screenshots/logs. Password-only sessions cannot perform MFA-required owner
actions. Password resets invalidate browser/native sessions using Identity security
stamps without regenerating application signing keys. Already-issued run leases
still expire normally. Public rollout invalidates older native tokens that lack the
new stamp binding; users sign in again.

## HTTPS boundary (explicit later deployment)

Candidate hostname: `api-staging.sleetvision.com` for owner-only testing, then
`api.sleetvision.com` for customers. Neither is created by this change. Keep
`sleetvision.com` on its existing static host and the update service separate.

Back up/restore-test the existing deployment before modifying configuration. Keep
the existing signing/encryption/lease/HTTPS keys. Public hosting requires:

- `Security:Issuer` exactly `https://<chosen-host>/`.
- `PublicHosting:Enabled=true`, `Host=<chosen-host>`, `IngressPort=7444`,
  `RequireVerifiedEmail=true`, `RequireOwnerMfa=true`.
- Exactly two Kestrel endpoints: existing `https://127.0.0.1:7443` for local
  administration and `https://127.0.0.1:7444` for tunnel ingress. Configure the
  existing local HTTPS certificate on both; do not replace licensing signing keys.
- `AllowedHosts` limited to the chosen hostname, `localhost`, and `127.0.0.1`.
- Configured account-mail delivery and a verified/MFA-enrolled owner in the DB.

`server/scripts/Test-PublicHostingPreflight.ps1 -ConfigPath <protected-candidate>`
checks configuration only; it does not deploy, read secret values to the console,
or verify provider delivery. The application repeats critical startup checks.
The existing private-only Install/Upgrade-StagingServices helpers intentionally
reject two-port/public configurations. **Do not loosen those guards or run them
as a public migration tool.** A reviewed public service/config transition with
restored-data and previous-binary checks is still required.

Configure the existing tunnel's new hostname to `https://127.0.0.1:7444`, with
`originServerName: localhost`, its existing public certificate/trust bundle as
`caPool`, and TLS verification enabled. Verify the actual certificate covers
localhost and renew it before expiry. Give the connector read access only to that
public trust file, never the private PFX. Preserve other ingress rules and the
catch-all 404. Do not forward 7443, PostgreSQL, or the older foundation service.
Use the new DNS CNAME only for the exact approved hostname; no router/firewall opening.

Customer ingress is identified by the **local socket**, before forwarding headers.
It requires the exact public host, loopback peer and origin HTTPS; forwarding headers
cannot turn it into local administration. Only account/connect/API/support/community,
OIDC discovery and the stylesheet are allowed. Owner and health routes return 404.
Owner action handlers also reject ingress independently. Local admin requests require
localhost/127.0.0.1 on 7443. Only the nearest loopback proxy's IP/protocol forwarding
is trusted; forwarded host is never trusted. Cloudflare must append the true client
address; verify the actual chain externally before relying on IP rate limits.
Never configure “Cache Everything” for account/API routes; responses are `no-store`.

Set up a whole-host owner-only Cloudflare Access policy **before** staging DNS, and
require the matching Access JWT at the connector. Browser-only staging checks can
use this. Apollo's licensing client does not inherit browser Access cookies: unlike
its separate private-updater helper, licensing has no Access integration. **Do not
claim native PKCE/lease acceptance passed through this policy.** Complete native
testing using a reviewed private-network or tightly restricted pilot arrangement;
do not embed a shared Access service token in a customer build or disable Access
merely to make a test pass. Customer hosting ultimately uses Apollo authentication,
not an additional Cloudflare OTP prompt on each native API request.

Configure the customer's compiled `APOLLO_AUTH_ISSUER` and existing public lease
SPKI for the final address. Do not trust a key fetched on first use or ship secrets.

## Backups for the second Windows PC

First run `Backup-VerifyStaging.ps1` as documented in backend-operations.md. Its
protected snapshot includes database, existing config/signing material, cookie keys
and packages, and verifies an isolated PostgreSQL restore/migration. Restored checks
disable email and Discord so they cannot send real messages or change roles.

On the recovery PC, install [age](https://github.com/FiloSottile/age) from its official
source and generate an identity with `age-keygen -o <private-identity-file>`. Protect
that file, keep an additional offline recovery copy, and supply only its public
`age1...` recipient to the server. Losing the private identity loses these backups.
The server does not need the decryption identity.

`tools/Get-AgeTestTool.ps1` pins the official Windows v1.3.2 ZIP and extracted binary
SHA-256 values. For a reviewed existing verified snapshot:

```powershell
./server/scripts/Export-EncryptedBackup.ps1 -VerifiedBackup <protected-verified-folder> `
  -Recipient <PUBLIC-age1-recipient> -AgeExecutable <absolute-age.exe-path> `
  -AgeSha256 2821a4ed191da07372acd302e5f6feae7a7985e285e1417765ebe74025af45f0 `
  -OutputFile <new-absolute-backup.tar.age>
```

The exporter rejects redirections/changed dumps/existing output, uses a strict
backup-file allowlist and streams Windows tar directly into age. No plaintext
archive or unrelated development logs are produced. Transfer only the `.age` file
to a private share on the second PC, compare SHA-256 at both ends, then decrypt and
restore into an isolated cluster. Never extract over a running deployment. The
included old `postgres-admin.dpapi` is bound to its original Windows account; a
new recovery host needs reviewed database-role credentials, not a claim that DPAPI
is portable. Application data/signing keys must remain unchanged through recovery.

Schedule daily exports/transfers only after configuring a restricted share/service
identity and proving recovery. Monitor failures; keep several dated backups. Apply
the diagnostic retention/deletion ledger when restoring; old backups must not
silently resurrect deleted reports. Off-PC scheduling/transfer/restoration are
**not configured or verified** while the owner defers the destination.

## Acceptance before paying-customer promotion

The October 8 testing route is an explicit owner-authorized exception to the
previous private-only rollout preference. It is not a pass for deferred recovery
or unperformed real-client checks below.

1. CI and complete local checks pass for the exact candidate; restore current data
   into isolation and compare rows/keys. Retain the previous binary/config.
2. Real verification/reset mail arrives; owner authenticator/recovery works.
3. Off-PC encrypted backup decrypts and restores with existing records and keys.
4. Owner-only HTTPS staging rejects anonymous/wrong identities, invalid Access JWT,
   spoofed forwarding/host headers, and every owner route through ingress.
5. Complete native browser/PKCE sign-in, redemption, activation, renewal/expiry,
   lost-network recovery, two-PC transfer, support isolation and safe cancellation.
6. Verify certificate renewal, controlled service/tunnel restart and monitoring.
7. Owner explicitly promotes the customer route. A push/merge does not deploy.

Rollback: disable the new route first, restore the previous tested binary AND its
private-only config, then check localhost health. Do not run destructive Down
migrations against live data. Leave additive tables intact; never restore an older
binary behind a public route whose security checks it does not implement.

Commercial engine delivery/protection and real customer installer acceptance are
separate unfinished requirements. Windows publisher signing remains deferred by
owner choice. None of this makes a client uncrackable or guarantees zero regressions.

References: [Cloudflare Tunnel](https://developers.cloudflare.com/tunnel/),
[origin TLS parameters](https://developers.cloudflare.com/cloudflare-one/networks/connectors/cloudflare-tunnel/configure-tunnels/origin-parameters/),
[ASP.NET trusted proxies](https://learn.microsoft.com/aspnet/core/host-and-deploy/proxy-load-balancer?view=aspnetcore-10.0),
[Identity MFA](https://learn.microsoft.com/aspnet/core/security/authentication/mfa?view=aspnetcore-10.0),
[Resend sending API](https://resend.com/docs/api-reference/emails/send-email).
