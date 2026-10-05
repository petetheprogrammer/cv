# Private update staging (not a customer release)

The approved hostname is `updates-staging.sleetvision.com`. Cloudflare Zero Trust
Free was visibly confirmed October 5, 2026. The existing connector is running;
this change has NOT edited its configuration, added DNS/routes, installed an
update Windows service or exposed licensing, the owner dashboard or PostgreSQL.
No signing provider/certificate was supplied: use private, unsigned installers
only. A code push does not publish application updates.

Subsequent read-only dashboard check: the exact hostname has a saved Access
application with no path restriction, a single Allow policy including only the
owner's exact email, and One-time PIN as the only selected identity provider.
The all-providers switch is off. No additional Cloudflare policy creation is
needed; connector enforcement and authenticated HTTPS verification are still
pending. Keep these separate from completion of the login configuration.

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
   **The elevated service installation/recovery path is prepared, not yet run.**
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

## Cloudflare boundary before any DNS route

The account owner must create a Self-hosted/Public DNS Access application for
the ENTIRE exact hostname (no path restriction). Use one Allow policy matching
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
native HTTPS testing is a separate unfinished integration. Never disable Access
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
uninstall/repair/cancellation, real HTTPS update, production signing/reputation,
Python/CUDA runtime and commercial engine/customer readiness remain unverified.

Official references: [Cloudflare Access application setup](https://developers.cloudflare.com/cloudflare-one/access-controls/applications/http-apps/self-hosted-public-app/),
[connector Access JWT validation](https://developers.cloudflare.com/cloudflare-one/networks/connectors/cloudflare-tunnel/configure-tunnels/origin-parameters/),
[Velopack signing](https://docs.velopack.io/packaging/signing).
