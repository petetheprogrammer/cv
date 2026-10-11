# Private update staging (not a customer release)

The separate [unsigned beta origin](unsigned-beta-updates.md) is now implemented
locally, not activated. It does not change this private service or its Access
rules. This document describes the existing private staging installation.

The approved hostname is `updates-staging.sleetvision.com`. Cloudflare Zero Trust
Free was visibly confirmed October 5, 2026. The separate update Windows service
is now installed and the approved hostname routes through the existing healthy
connector, with an owner-only Access application and connector JWT enforcement.
Licensing, the owner dashboard and PostgreSQL have NOT been exposed.
No signing provider/certificate was supplied: use private, unsigned installers
only. A code push does not publish application updates.

Subsequent read-only dashboard check: the exact hostname has a saved Access
application with no path restriction, a single Allow policy including only the
owner's exact email, and One-time PIN as the only selected identity provider.
The all-providers switch is off. Anonymous requests, including a fake Access JWT,
receive HTTP 302 to the team's Access login rather than artifact bytes. The owner
completed OTP login and manually confirmed the signed manifest appears in an
ordinary Chrome tab. The browser-controlled tab reported `ERR_BLOCKED_BY_CLIENT`;
no security settings were disabled. Authenticated binary-download checks and the
native client flow are still pending. This is not an independent test of every
connector JWT validation case or wrong-account login.

The initial publication is the harmless isolated updater fixture (1.0.1), NOT
the actual Apollo customer installer. Do not give it to customers or install it
over Apollo. The private Apollo candidate still has no configured network feed.

## Separate origin

`server/Apollo.UpdateHost` is independent of `Apollo.Server`. It has no database,
identity, dashboard, upload, remote-control or key-generation endpoints. It only
binds IPv4 loopback. Configuration sources/URL overrides are cleared; the explicit
`APOLLO_UPDATE_HOST_CONFIG` file contains `root` and `port` only. Example:

```json
{"root":"D:\\SleetVisionUpdateStaging\\publication","port":5089}
```

The publication directory contains a bounded `publication.json` index with
`schema:1`, `privateTest:true`, and `files:[{file,size,sha256}]`. It permits only
`manifest.json`, explicitly named Apollo stable/staging full packages and Setup
executables. It rejects reparse-point paths, duplicate names, unknown fields,
missing/mismatching files and non-private publications. Files are hashed at startup
and held read-only with Windows write/delete sharing denied. Four concurrent
downloads are allowed; excess requests return 503. All other paths are 404;
only GET/HEAD are accepted. `/health/ready` returns 204 after publication checks.
No directory listing, static-file middleware, request logs or forwarded-header
trust. Local administrators remain trusted; this is not a local-admin sandbox.

The host validates publication hashes, not the publisher's signature. The desktop
MUST verify its pinned signature and all metadata restrictions independently.
The local service cannot publish/sign updates and must have only read access.

## Prepare, then install deliberately

1. Follow [application updates](app-updates.md) to build/test a candidate with
   the staging public signing key, channel and HTTPS manifest address. Protect
   the private test signing key; never copy it into this origin or an artifact.
2. Sign the final package bytes with their exact final HTTPS URL. Prepare a NEW
   immutable local publication (no upload happens):

   ```powershell
   ./tools/New-UpdatePublication.ps1 -PrivateTest -Manifest <signed-manifest.json> -Package <full.nupkg> -Installer <Setup.exe> -OutputDirectory <NEW-publication-folder>
   ```

3. In an owner-approved elevated PowerShell with .NET SDK available, run:

   ```powershell
   ./server/scripts/Install-UpdateHost.ps1 -PublicationDirectory <NEW-publication-folder> -Root D:\SleetVisionUpdateStaging -Port 5089
   ```

   This refuses an existing root/service/occupied port. It publishes with at most
   two jobs, validates the publication, grants administrators/SYSTEM full access
   and LocalService read/execute, installs `SleetVisionUpdateStaging` under
   `NT AUTHORITY\LocalService`, and sets automatic startup plus 10/30/60-second
   recovery delays (reset daily, non-crash failures included). Config location is
   set only in the service's registry environment. No passwords are required.
   No firewall, tunnel, database, licensing or existing service is modified.
   Startup waits up to 30 seconds for genuine HTTP readiness rather than assuming
   SCM's Running state means the listener is ready.
   **Installation and a controlled service restart have now passed locally.**
4. Inspect identity/startup/recovery and test a restart of ONLY this new service:

   ```powershell
   sc.exe qc SleetVisionUpdateStaging
   sc.exe qfailure SleetVisionUpdateStaging
   sc.exe qfailureflag SleetVisionUpdateStaging
   curl.exe --fail http://127.0.0.1:5089/health/ready
   Restart-Service SleetVisionUpdateStaging
   curl.exe --fail http://127.0.0.1:5089/health/ready
   ```

   Verify its PID has exactly the loopback listener and compare hashes with the
   index. Do not describe a successful process restart as an SCM recovery test.

### Host verification, October 5

- `SleetVisionUpdateStaging`: Running, automatic startup, LocalService identity;
  10/30/60-second restart actions, daily reset, non-crash failure recovery enabled.
  A controlled service restart changed the PID and restored HTTP 204 readiness.
- The service PID has only `127.0.0.1:5089`. All three fixture files downloaded
  with exact indexed length/SHA-256. `/owner`, `/publication.json` and
  `/credentials.json` returned 404. An unelevated read of the service directory's
  ACL was denied; it is not served from a writable repository publication.
- Preserved the tunnel's non-ingress configuration and credentials. Backed up
  its original catch-all-only config in its protected directory, validated the
  candidate, and restarted ONLY Cloudflared. Local connector readiness was 200
  and Cloudflare's API again reported Healthy. Automatic startup/LocalService/
  recovery settings remained unchanged.
- Added only the approved update-host ingress plus the original catch-all 404.
  `cloudflared tunnel --config <protected-config> ingress validate` passed;
  `ingress rule` matched the update hostname to 5089 and the main domain's
  `/owner` request to the catch-all. `tunnel route dns --overwrite-dns=false
  <existing-tunnel-id> updates-staging.sleetvision.com` succeeded without forcing
  an existing DNS overwrite. A focused DNS API read confirmed one exact-hostname,
  proxied CNAME targeting the existing tunnel.
- No baseline licensing/foundation/database listeners were present on 5078,
  7443, 5432 or 15432 during this update task. They were not started, replaced,
  reconfigured or represented as healthy. No firewall/router/desktop changes.
- Evidence: ignored `artifacts/update-host-service-acceptance/` contains local
  installation, recovery settings, exact-download and connector restart results.
  These are not GitHub-hosted tests. No reboot or injected service crash was
  tested; configuring recovery is not proof of crash recovery or boot acceptance.

## Cloudflare boundary before any DNS route

For a new host, the account owner must create a Self-hosted/Public DNS Access
application for the ENTIRE exact hostname (no path restriction). Use one Allow policy matching
the owner's exact email, a short session and email one-time PIN or the chosen
identity provider. Never use Everyone, Bypass or an entire email domain. Record
the application's public AUD value and team name locally, not credentials.

After verifying the default-deny Access policy, back up the existing protected
tunnel configuration. Add only the approved hostname and read-only origin:

```yaml
ingress:
  - hostname: updates-staging.sleetvision.com
    service: http://127.0.0.1:5089
    originRequest:
      access:
        required: true
        teamName: OWNER_CONFIGURED_TEAM
        audTag:
          - OWNER_CONFIGURED_APPLICATION_AUD
  - service: http_status:404
```

Preserve the existing tunnel ID/credentials and every pre-existing ingress rule.
Use `cloudflared tunnel ingress validate` before an owner-approved connector
restart; create only the approved hostname's DNS route after origin readiness
and Access validation. Do not route 5078, 7443, 5432, 15432 or `/owner` here.
The connector's `access.required` validates Access JWTs before proxying requests,
including protection if an edge application is accidentally removed.

Acceptance must demonstrate anonymous requests never receive artifact bytes,
wrong identities are denied, owner browser login works, exact downloaded hashes
match, invalid/missing Access JWTs fail, and tunnel health survives a controlled
restart. No bypass/service token may be embedded in customer packages. The Qt
client does not automatically inherit the browser's Access session: authenticated
native HTTPS sign-in now uses the pinned, staging-only browser helper described
in [app updates](app-updates.md#private-staging-sign-in). The isolated authenticated
fixture passed on October 5; actual customer Setup acceptance is separate. Never disable Access
to make the updater test pass.

## Publication changes and recovery

Retain old immutable directories/indexes. Stop ONLY the update service, stage a
new hash-checked publication, change its protected `root` setting, run `--check`
with that service configuration, then start and validate locally before traffic.
If startup fails, restore the prior root/binary and restart this service only.
Do not mutate files while being served. A newer client will correctly reject
replayed older manifest sequences; publish a new signed sequence or use a
trusted manual repair installer rather than resetting client trust state.

No database migration/restore is involved in this origin. Preserve user settings
and external models during installer repair. Clean Windows installation,
uninstall/repair/cancellation, actual customer HTTPS update, production signing/reputation,
Python/CUDA runtime and commercial engine/customer readiness remain unverified.

Official references: [Cloudflare Access application setup](https://developers.cloudflare.com/cloudflare-one/access-controls/applications/http-apps/self-hosted-public-app/),
[connector Access JWT validation](https://developers.cloudflare.com/cloudflare-one/networks/connectors/cloudflare-tunnel/configure-tunnels/origin-parameters/),
[Velopack signing](https://docs.velopack.io/packaging/signing).
