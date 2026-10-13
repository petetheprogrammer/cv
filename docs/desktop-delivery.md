# Apollo Beta delivery from PROX

The Beta feed is `https://updates-beta.sleetvision.com/manifest.json`. The public
release is 0.4.3 as independently checked on PROX October 12, 2026. The next
desktop version is 0.4.4, which equips the matching Retro calibration automatically
and preserves disabled-control explanations. Its existing signed native descriptors
remain at `native-beta-0.4.1` because the script engines are unchanged; desktop
and script-package versions are independent.

Version 0.4.4 is being prepared for verification, not yet published. After passing
CI and merging, package the exact verified main artifact, sign a new manifest
with a sequence higher than the public feed, and approve publication through
Desktop releases. The owner authorized hybrid CI, merge after success, then
immediate publication of the exact verified artifact; this does not waive CI.
For update acceptance, leave the installed customer app
running until public publication is verified, then close and reopen it. It should
offer Update or Exit and install the published newer version when Update is selected. Keep the installed
copy untouched before this check; a local executable replacement would bypass
the customer update path. Real customer upgrade acceptance is separate from host
publication and automated isolated-updater tests.

## Release boundaries

- `distribution/beta-release.json` contains public configuration only: the Beta
  update authority and the existing, separate licensing and package authorities.
  The Beta private key is the nonexportable Windows key `Apollo.Update.Beta` on
  PROX. It is never given to GitHub or the host. Establish signing-key recovery
  before customer distribution; losing this key can require trusted reinstallation.
- Windows CI explicitly configures a Release customer build with development and
  internal tools OFF. Both PR and verified main artifacts carry the same public
  feed and trust settings. Identical-source CI reuse remains unchanged.
- The portable CPython 3.12.10 runtime includes 23 hash-pinned Windows wheels.
  No venv link, development Python path, pip, Torch or Ultralytics is distributed.
  Upstream test fixtures and sample ONNX models are excluded; licenses and CuPy
  JIT headers are retained. Third-party Python remains readable; Apollo's own
  modules remain compiled `.pyd` files. Downloaded archives/wheels are cached,
  but their hashes are checked on every assembly.
  The local full package is 2,127,294,992 bytes (about 2.13 GB), mostly NVIDIA
  libraries; Setup is 2,134,980,112 bytes. This is close to the 2 GiB limit, which
  packaging enforces. Version 0.4.3 adds reuse of unchanged cached package records
  when the origin supports HTTPS ranges. Clients on 0.4.1/0.4.2 need one full
  transition download; first installs stay full. Later download sizes depend on
  actual byte reuse, with a verified full-download fallback.
- `distribution/beta-native-packages.json` contains three **public signed native
  descriptors**, not models or secrets. Bundle preparation verifies each signature
  and compares the payload to the exact compiled engine descriptor. Engine-source
  changes require new signed descriptors. Each script still requires its own
  entitlement and device-bound lease. Register new versions through existing
  Host operations before distributing them; do not redeem customer keys again.
- Model weights, personal calibration files, accounts, device identities and
  personal settings are not copied into the customer package. Version 0.4.4 embeds
  a sanitized, reviewed Retro product calibration; existing tuning takes precedence.
  Encrypted-model activation remains a separate
  dependency; see [model protection](model-and-python-protection.md).

## After explicit CI and merge approval

Do not substitute a local build for the successful exact-main artifact. The first
release still needs CI, review and merge. Once queued, watch Control Room without
keeping a chat open.

1. Download the `desktop-FULL_COMMIT` artifact from successful main verification.
   Preserve its ZIP, JSON receipt and SHA-256 sidecar. Confirm all four required
   checks passed for that exact main commit, including cross-platform compatibility.
2. Follow [unsigned Beta packaging](unsigned-beta-updates.md#prepare-on-the-development-pc)
   to run `package-updater.ps1 -UnsignedBeta`, sign the manifest locally, and run
   `New-UpdatePublication.ps1`. Use the configured version and sibling package URL,
   e.g. `https://updates-beta.sleetvision.com/ApolloProject.Apollo-0.4.1-beta-full.nupkg`.
   Increase application version for an actual app update and the manifest sequence
   on every publication. Metadata expires after 14 days; refresh it before expiry.
3. Upload the reviewed, immutable publication into a **private draft** in the
   existing private repository. This is an explicit network write:

   ```powershell
   python tools/desktop_release.py upload --publication <publication-directory> `
     --candidate <candidate-directory> --verification-run <passed-main-run-id>
   ```

   The CLI uses Git Credential Manager or `GH_TOKEN` in memory. No token belongs
   in arguments, receipts or chat. It never publishes the GitHub release, changes
   the host, or retries an uncertain write. If an upload stops, inspect that draft
   before retrying. `desktop-release.json` is the small non-secret review receipt.
4. In **Control Room -> Desktop releases**, select the receipt. For first setup,
   choose **Prepare first host setup**, review, then approve. For the already
   configured primary host, choose **Publish desktop release** with the approved
   timing instead; do not rerun host setup. The owner-only
   workflow verifies main, the latest verification attempt, candidate hashes,
   canonical signed manifest and exact tested application bytes in the package.
   It produces `desktop-request-RUN` and builds `desktop-origin-RUN` from that
   verified source on GitHub's Windows runner. No host-side build occurs.

The Setup executable is unsigned by Windows. Its bytes are bound to the owner's
reviewed candidate/publication hashes; the native manifest signature covers the
full update package. Initial Setup still needs HTTPS and deliberate owner review.
Neither a green workflow nor a draft upload means customers have an update.

### Draft access and download compatibility follow-up, October 12

The first preparation run, `38220192380` for main `39403fb`, failed after request
field validation. Its generic exception handler did not retain the failing API
endpoint/status, so the original HTTP response cannot be confirmed from that log.
The job had `contents: read`, while GitHub restricts draft visibility to callers
with push access ([GitHub release API documentation](https://docs.github.com/en/rest/releases/releases#list-releases)).
The local fix grants `contents: write` only to the owner-dispatched approval job
on main. This is a temporary repository-scoped Actions token, not a new stored
credential. Workflow defaults and ordinary PR verification remain read-only;
checkout does not persist credentials. The approval CLI rejects write/upload
operations and still verifies the owner, exact main, successful tests, draft,
hashes, signatures and tested application bytes. The host consumes approved
Actions artifacts and needs no additional token permission.

A separate read-only probe reproduced HTTP 415 when the Actions artifact endpoint
received `Accept: application/octet-stream`. Downloads now select the media type
by endpoint: release assets use octet-stream; Actions archives use the JSON API
media type to obtain their signed redirect. Storage redirects remain allowlisted,
receive no GitHub authorization header, and retain download size/hash checks.

Preparation now reports its current stage and sanitized API endpoint/HTTP status.
It never prints API response bodies or signed storage URLs. The initial validator
reports request fields only; signature success is reported after downloading and
verifying the publication. Upload uncertainty warnings apply only to upload mode.

Local transport/provenance/workflow tests and real read-only downloads of the
existing candidate metadata and main test artifact passed, including SHA-256
verification. These live probes used the existing owner credential, not a hosted
job token; the corrected hosted approval remains unverified until reviewed CI and
merge are authorized. Existing private draft assets are preserved. A failed
approval must not be used for host setup. Keep exact-main provenance when preparing
the next candidate; do not relabel the existing candidate as a newer commit.

## One-time host installation, after approval

Use the exact approved main versions of `Install-DesktopAgent.ps1`,
`Invoke-DesktopAgent.ps1`, `Desktop.Common.ps1`, `Deployment.Common.ps1`,
`HostOperations.Common.ps1` under `server/scripts/deployment`, and
`server/scripts/Install-UpdateHost.ps1`, preserving that relative layout.
In an administrator PowerShell on the existing Windows host:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\server\scripts\deployment\Install-DesktopAgent.ps1 `
  -BackendAgentHome D:\ApolloLicensingStaging\deployment-agent `
  -AgentHome D:\ApolloDesktopBeta -ApprovalRun <successful-prepare-run> -Port 5090
```

Use an unused loopback port and a new directory. Setup checks its operational
source bytes against exact approved main before installation, verifies GitHub
artifact digests, the manifest signature and publication hashes. It reuses the
existing protected v2 agent token **read-only**. Its existing repository-scoped
Actions/Contents read and Deployments write permissions cover this workflow;
do not add signing keys or use an unscoped token.

Setup installs `SleetVisionUpdateBeta` as LocalService and the separate SYSTEM task
`ApolloDesktopPublication` at one-minute intervals. It starts with its publication
queue **paused** and the initial reviewed release available on loopback. The
existing backend agent, database, private updater, tunnel, tokens and signing
keys are preserved. The read-only status command is:

```powershell
powershell -NoProfile -File D:\ApolloDesktopBeta\scripts\deployment\Invoke-DesktopAgent.ps1 `
  -AgentHome D:\ApolloDesktopBeta -Status
```

Do not rerun setup over an existing/partial installation; preserve it for diagnosis.
Separately approve the Cloudflare DNS/tunnel route for
`updates-beta.sleetvision.com` to the new loopback port. Expose only indexed
manifest/package/Setup GET/HEAD paths, keep health and management paths private,
and preserve the existing private updater's Access policy. The installer does
not edit DNS or ingress. Public HTTPS and real external downloads must be checked
after that route is activated. No root certificate import is required.

## Routine updates and scheduling

Prepare, sign and upload each exact-tested release on PROX. Select its receipt in
Desktop releases -> **Publish desktop release**. Choose **Now**, a daily window
(default 2-3 AM Eastern), or a future date in Eastern time. Review the version,
source, signature hash and schedule, then approve. Reviews expire after five
minutes and are single-use; main/provenance/report checks run again on approval.

Use **Resume** separately if the queue is paused. **Pause**, **Cancel** and **Status**
do not require a new build. Pausing retains the pending release; cancel discards
it. A one-time date has a one-hour start window; missing it pauses publication
until a new review. EDT/EST transitions are handled by the timezone; ambiguous
or nonexistent local times are rejected by the UI.

The desktop agent independently verifies owner/workflow/source/artifact/signature
and sequence before copying immutable allowlisted files. It checks for newer
approvals and schedule expiry immediately before mutation. Only the Beta update
service's configuration and process are switched. A journal restores the previous
publication after a failed or interrupted switch and pauses failures. The entire
installed origin file inventory is pinned, not just its launcher EXE. Previous
releases and evidence remain local for recovery; storage cleanup is manual for now.

Control Room reads the separate `apollo-desktop-primary` GitHub deployment report.
Stable reports refresh at most every five minutes; observations over ten minutes
old are marked stale. **Published** means the host verified its local service and
manifest, not proof of public DNS/TLS or successful upgrades on customer PCs.
Approval completion and actual host completion are deliberately separate.

The reporter rotates to a new observation only when GitHub explicitly rejects a
status because the current deployment record is full. Historical records remain;
authentication errors, unrelated 422 responses and timeouts do not rotate records.
The replacement is fresh only after its status write succeeds. Publication pause,
pending releases, installed content and approval requirements are preserved.
See [the reporting repair procedure](host-operations.md#applying-the-reporting-repair-to-an-installed-agent)
for updating the existing installed scripts after approved verification. Merely
publishing a desktop or backend release does not update these agent scripts.

Customers install Setup once. Their next cold start after a newer valid release
shows Update or Exit. Active sessions continue until a deliberate safe restart.
An outage permits the installed version unless a required update was already
confirmed. Existing standalone previews cannot learn this new feed automatically.

## Local verification and remaining acceptance

The configured C++ build, nine affected CTests, 23 compiled-module imports,
portable ONNX CUDA convolution and CuPy JIT (also with development paths removed),
offline review/provenance/archive tests, real
ECDSA tamper/expiry tests, publication rollback and agent pause/schedule/recovery
fixtures passed. Browser acceptance covers review, approval, Eastern scheduling,
bootstrap separation, HTML escaping and mobile layout. Existing backend deployment
and host-operation suites still pass. No real host service or GitHub write is used
by these fixtures.

A real local Beta Setup/full package was produced, with all 5,274 staged files
verified byte-for-byte inside the package. The isolated Beta updater fixture also
completed 1.0.0 -> 1.0.1 with restart and user-data preservation. These are local
acceptance artifacts, not an approved main release; they must not be uploaded as
if they were CI artifacts or distributed to customers.

Before customer distribution: successful CI/merge, native descriptor registration,
first-host activation with public HTTPS checks, clean-PC Setup/runtime acceptance,
and a real upgrade between two approved versions remain required. Windows publisher
signing, model delivery, gameplay acceptance and commercial readiness are separate.
