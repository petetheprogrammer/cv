# SleetVision subscriber Discord

Prepared October 4, 2026. Backend integration is **disabled by default, not
deployed**. The owner chose a new SleetVision server with one shared Subscriber
role. Creating a Discord server does not launch the licensing backend. Existing
deployments, databases, signing keys, tunnel and public routes are unchanged.

## Customer flow and payment boundary

Sign in to the Apollo browser portal, open `/community`, join through the
invitation, accept the Discord rules, and choose **Link my Discord account**.
Confirm the disclosure and authorize the correct Discord account. A login older
than five minutes requires signing in again. The worker manages Subscriber in the
background; refresh the account page to see eligibility and sync status.

Any currently paid script subscription or active redeemed owner-issued manual key
unlocks the shared members category. Manual keys are an explicit owner decision,
not automatically verified payment. Owner test grants remain ineligible. The
invitation alone grants nothing. Expiry removes Subscriber, not server membership;
welcome/rules/renewal channels remain available. Disconnect queues role removal
and then deletes the link; it does not cancel billing. Already-read/copied content
cannot be revoked.

**Payment-provider selection, checkout and verified webhooks are NOT implemented.**
Adding a payment method alone will not enable automation. Verified, idempotent
provider events and reconciliation must populate the subscription/entitlement
records first. Checkout redirects, screenshots, Discord Nitro, Owner privileges
and owner script-test grants are not payment evidence. There is no customer
endpoint for marking oneself paid and no development bypass for Discord roles.

## Owner setup (free Discord features)

1. Create a private server for SleetVision. Its display name may differ; setup
   verifies the exact Server ID and shows the current name for confirmation.
   Do not publish the invitation yet.
2. Create **SleetVision Subscriber** in the
   [Discord Developer Portal](https://discord.com/developers/applications).
   Use a bot, never a normal user token/self-bot. Keep Public Bot off, enable
   owner-account MFA and leave privileged gateway intents off.
3. Authorize Guild Install with scope `bot`, permission **Manage Roles**
   (`268435456`). No Administrator, message content or member-list intent is
   needed. The optional channel-setup helper also needs temporary Manage Channels
   (`268435472` combined) and the ordinary channel permissions it sets in
   overwrites, which normally come from @everyone. Remove temporary management
   permission after setup; do not grant Administrator to resolve a setup error.
4. Create the ordinary **Subscriber** role with no server-wide permissions.
   Place the bot above Subscriber and below owner/admin. Do not expose Subscriber
   through onboarding/reaction-role menus or assign it manually to unlinked users.
5. With Developer Mode enabled, copy the Server ID and Subscriber Role ID. Record
   the app's Client ID. IDs are not secrets. Keep the bot token and OAuth client
   secret in protected local configuration only, never chat, Git, screenshots,
   terminal arguments, CI or support tickets.
6. In OAuth2, register exactly `https://HOST/community/callback`, matching the
   account portal's issuer. A locally trusted staging test can use
   `https://localhost:7443/community/callback`. Do not bypass HTTPS validation.
7. Create an invitation to the welcome area, using `https://discord.gg/CODE`.
   Verify channel permissions using a non-owner account before inviting members.

Suggested layout:

The optional helper previews without credentials and requires a separate explicit
Apply/CREATE confirmation. It asks for the bot token in a hidden **local** prompt
and retains no credentials. Authorize temporary Manage Channels first:

```powershell
# Replace these two non-secret IDs with your own, then preview:
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/discord/Set-UpDiscordServer.ps1 -ApplicationId APPLICATION_ID -GuildId SERVER_ID
# To create the channels, repeat with -Apply. Never put a token on this command.
```

It verifies the selected application/server, creates a zero-permission role and
11 channels/categories, and reuses only exact matches on a rerun. Mismatched
existing permissions stop setup rather than being overwritten. Rate limits or
interrupted requests also stop it; inspect/retry later. Partial new channels are
preserved. It never deletes/moves existing channels, creates an invite, posts
messages, configures payments or enables the deployed backend. Move the bot above
Subscriber, remove temporary Manage Channels, and manually test permissions next.

The private category and children include an explicit **bot-member** View Channel
override. The bot is verified through its managed role's `bot_id`; customers still
need Subscriber and @everyone remains denied View Channel. This prevents the bot
from locking itself out of the parent before it creates the child channels. The
override is not an Administrator grant or a subscription grant, and setup never
assigns Subscriber to itself or any customer. It does not read channel messages.

If an earlier helper created MEMBERS without that override, it can fail creating
`announcements` with HTTP 403 / Discord code 50013 despite sufficient guild-level
permissions. As owner, edit **MEMBERS > Permissions**, add the setup bot under
**Members** (not the Subscriber role), allow **View Channel**, leave other bot
overrides neutral, and save. Keep the @everyone deny and Subscriber allow. Then
rerun setup. It still refuses mismatched existing permissions rather than
silently overwriting categories or unrelated channels. If prior child channels
exist, review their matching bot override too; do not broaden customer access.

After an Apply attempt, the helper writes a small allowlisted troubleshooting
report to `%LOCALAPPDATA%\Apollo\DiscordSetup\last-result.json`: success flag,
fixed operation, HTTP status, bounded numeric Discord error code, a predefined
channel-plan label/parent-presence flag, and advisory missing-permission names
from the bot/default roles. Additional custom bot roles are not modeled by this
advisory report. No token, raw exception/HTTP body, URL, header, arbitrary role or
server name, user list, or message content is written. Unavailable role metadata
is reported unknown. This local report is not automatically uploaded.

Server names are mutable labels, not the authorization boundary. A differently
capitalized or renamed server with the selected ID is accepted only after the
owner confirms its actual name and ID. A mismatched returned ID is rejected even
if the name matches. The setup helper explicitly enumerates Windows PowerShell
REST collections so unrelated bot/default roles do not contaminate permission
checks, and retries reuse individual matching channels rather than creating
duplicates. An earlier exact-name check stopped live setup before any writes;
the replacement token had authenticated successfully. No credentials are saved
by the helper, so a new attempt requires local entry again, not another token
reset unless that replacement was exposed.

| Category / channel | Access |
| --- | --- |
| START HERE / `welcome`, `rules`, `subscribe-and-renew` | Everyone reads; owner writes |
| MEMBERS / `announcements` | Subscriber reads; owner writes |
| MEMBERS / `general`, `script-chat`, `setup-help`, `suggestions` | Subscriber reads/chats |
| MEMBERS / `Members Voice` | Subscriber joins/speaks |

Explicitly deny MEMBERS **View Channel** to @everyone, then allow it to Subscriber.
Synchronize child permissions; announcements additionally denies sending messages
and creating/sending in threads. Another role/member overwrite can bypass a deny,
so verify all overrides. Keep default public channels empty or deliberately move
them; never post paid content there. Use the private account support portal for
billing and diagnostics: `setup-help` is a group chat, not private support tickets.

Official references: [OAuth](https://docs.discord.com/developers/topics/oauth2),
[permissions](https://docs.discord.com/developers/topics/permissions), and
[rate limits](https://docs.discord.com/developers/topics/rate-limits).
The bot uses REST only and may appear offline in Discord. Customers request only
`identify`, not email, messages, friends, other servers or automatic joining.
ASP.NET's maintained OAuth handler performs confidential authorization-code
exchange with protected state/correlation cookies; this does not claim Discord
PKCE or modify the desktop's OpenIddict PKCE sign-in.
Only the community pages allow `https://discord.com` in CSP form-action for the
POST-to-OAuth redirect; password/support forms retain same-origin-only policy.
Browsers can enforce [form-action across redirects](https://developer.mozilla.org/en-US/docs/Web/HTTP/Reference/Headers/Content-Security-Policy/form-action),
so live browser acceptance must include that redirect, not just HTTP unit tests.

## Deployment configuration

Merge the following into a **reviewed new deployment's protected configuration**,
not the repository or running old staging binary. Placeholders are not credentials.

```json
{
  "Discord": {
    "Enabled": false,
    "ClientId": "APPLICATION_ID",
    "ClientSecret": "ENTER_LOCALLY_ONLY",
    "BotToken": "ENTER_LOCALLY_ONLY",
    "GuildId": "SERVER_ID",
    "SubscriberRoleId": "ROLE_ID",
    "InviteUrl": "https://discord.gg/INVITECODE"
  }
}
```

The section is optional and defaults off. Enabling incomplete configuration fails
with a value-free error. Back up the original database/keys, review the additive
`DiscordCommunity` migration, publish a tested version, and apply migrations
explicitly under [backend operations](backend-operations.md). Only two new tables
are added; the existing licensing/account/billing tables are unchanged. Do not
recreate a cluster, reset accounts, regenerate keys or seed fake payments to test.

Keep disabled until bot permissions and paid-state ingestion are reviewed.
Disabled means **all role work stops, including removals**: it is not a kill switch
for existing roles. Remove roles before disabling, or remove them manually in
Discord. Changing the configured guild/role cleans old targets using their stored
IDs and deletes those links; keep access to the old target until cleanup finishes,
then customers relink. No automatic transfer of paid roles to a new guild occurs.

Rollback must retain the additive tables/cleanup queue. Do not run Down with active
links: it destroys the information needed to revoke roles. An old binary does not
process the queue; finish removal or retain a compatible worker. After restoring
a backup, reconcile billing/deletion requests before enabling role writes.

Owner-restricted HTTPS staging still needs Cloudflare Access **before** an app
route, a tested HTTPS issuer/callback, AllowedHosts and trusted proxy configuration.
No route or firewall change is made here. OAuth rejects a request origin differing
from Security:Issuer. An owner-only staging address cannot serve customers. Public
identity hardening, service supervision, billing and existing commercial release
blockers remain separate prerequisites.

## Eligibility, synchronization and privacy

For the October 11 first-launch profile desktop build, put the complete
[`discord-download-disclosure.txt`](discord-download-disclosure.txt) notice next
to its download link. It explains the automatic local scan, memory-only pending
profile, verified account linking, server-observed IP and collection controls.
This repository change prepares the post; it does not publish to Discord or
claim that a downloader has read it. The existing account upload acceptance is
preserved, and no diagnostic payload is sent to Discord.

- Required: enabled Apollo account, unrevoked started Subscription-source
  entitlement, its own account's linked subscription for the same product,
  subscription State Active and PaidThrough strictly in the future. Entitlement
  expiry also limits access. Trials, owner grants and Bundle sources do not qualify.
- CancelAtPeriodEnd keeps access until PaidThrough while State remains Active.
  PastDue, terminal Canceled/Expired, revoked entitlement and disabled account deny
  access. No failed-payment grace is assumed. The provider adapter must implement
  the agreed refund/dispute policy and handle duplicate/out-of-order events.
- Checks normally recur every minute. Due times and disconnects persist across
  restart. Per-link locks serialize replicas/unlinks without holding licensing,
  device or account locks across HTTP. Calls time out; rate-limit delays respect
  Discord responses and transient errors back off. No network work enters desktop
  capture, inference or USB processing.
- Outages/stopped services/bot permission mistakes can delay both granting and
  **revoking** a role. There is no instantaneous revocation guarantee. Use manual
  Discord role removal for a prolonged outage; paid script leases are independent.
- Only the managed role is added/removed with individual PUT/DELETE calls. Other
  roles are preserved, no users are kicked/banned, and no member list is collected.
  The bot refuses managed/privileged subscriber roles and waits for membership
  screening instead of bypassing it by assigning a role. It does not clean up
  manually granted Subscriber roles on unlinked users.
- Account linking requires authenticated cookie, CSRF, explicit disclosure, recent
  login, protected OAuth state and a database-backed five-minute one-use attempt.
  One verified Discord ID belongs to one Apollo account and vice versa. Switching
  accounts mid-flow cannot attach the identity to the new account.
- Stored: Apollo account ID, Discord user/guild/role IDs, link/disconnect/next/last
  check times, fixed status and failure count. Pending OAuth stores only a nonce
  digest and expiry. Discord access/refresh tokens are used only in memory, not
  persisted in cookies/database/artifacts/logs. Future proxy logs must also redact
  callback query strings. No technical profile/HWID/private ticket goes to Discord.
- Disconnect blocks future grants immediately. The ID is retained during outages
  until removal/member absence is confirmed, then deleted. Audit records contain
  the Apollo account/action, not Discord ID. Backups follow operational retention
  and deletion-replay requirements. Discord's Authorized Apps revocation alone
  is neither an Apollo disconnect nor a billing cancellation.

## Verification and unfinished work

Automated tests exercise the real ASP.NET OAuth handler with fake Discord HTTP
responses and disposable PostgreSQL. They never contact Discord or the hosting
database. This is not evidence of a live OAuth consent or payment-provider event.

```powershell
$env:DOTNET_PROCESSOR_COUNT = '2'
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -MaxBuildJobs 2 -Results artifacts/discord-verification
```

Local evidence (October 4, 2026): baseline 28 backend passed, zero failed/skipped;
final **65 passed, zero failed/skipped**, including 37 additional Discord cases.
The isolated three-row backup/restore and EF pending-model check also passed.
The initial expanded run had two new test-fixture errors (missing antiforgery
form on the disabled page and an uninserted fixture product); both were corrected,
not skipped. All original 28 tests remained passing. PowerShell setup: **33
checks passed**; CI-policy Python tests: **4 passed**. Evidence:
`artifacts/discord-final/backend.trx`, `artifacts/discord-final/lease-contract.json`
and `artifacts/discord-ci-policy.xml`. The lease is genuine ASP.NET test output;
its native verifier was not rerun locally for this Discord-only task.

Additional commands from `server/` (using the installed dotnet executable):

```powershell
dotnet restore Apollo.Server.Tests --locked-mode -maxcpucount:2
dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build
dotnet ef migrations script 20261002124708_LicensingAndSupport 20261005011551_DiscordCommunity --project Apollo.Server --configuration Release --no-build --output ../artifacts/discord-migration.sql
```

CI policy command from the repository root:
`.deps/ApolloPython/Scripts/python.exe -m pytest tests/unit/ci_policy_tests.py -q -p no:cacheprovider --junitxml=artifacts/discord-ci-policy.xml`.
SQL review confirmed only the two new tables/indexes/history entry. No migration
was applied to either hosting deployment. Both readiness endpoints stayed healthy;
the connector stayed running and all existing listeners stayed on loopback.
Desktop/GPU/capture/physical Titan tests were not run locally for this change.

Before real membership, use two non-owner Discord accounts, a private test guild
and a payment-provider **sandbox** to verify nonpaying denial, payment grant,
cancel-at-period-end/expiry, unrelated-role preservation, revoke/unlink/relink,
wrong-account OAuth, permission errors/outages/retries, rejoining, screening, and
category/channel inheritance. Do not seed fake paid records in the hosting DB.

The setup helper has an offline PowerShell suite (no Discord credentials/network):
`powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/discord/Test-DiscordSetup.ps1`.
After the server-identity/REST-array fix, **42 checks passed** locally (up from the
33-check baseline), including renamed servers, actual-name/ID confirmation,
wrong-ID rejection, non-enumerated REST responses, safe reruns, and preservation
of existing public channels. The new cases reproduced both defects before their
fixes; no failing check was skipped. This is not live Discord permission evidence.
The subsequent private-parent fix and allowlisted diagnostics expand the same
offline suite to **70 passed**, including bot-member-only view access, continued
customer denial, unverified-bot rejection, JSON role objects, missing permission
reporting, redaction, and recovery only after exact owner repair of a legacy
private parent. Live diagnosis confirmed the token worked and Discord
denied `announcements` creation under MEMBERS with 403/50013; final live setup
still requires correcting the existing category's bot-member override.
CI runs it on Windows and the expanded backend tests against disposable PostgreSQL.
Build scripts cap parallel jobs at two. The remaining desktop CI checks still
apply to a PR, even though local desktop/hardware tests are outside this task.

Pending: repair/verify the existing bot category permissions, non-owner
permission acceptance, protected backend Discord credential provisioning, payment
provider/checkout/verified events, new-binary deployment/migration, public identity
hardening and the existing release requirements. Local tests are not GitHub CI
results and neither guarantees zero regressions.
