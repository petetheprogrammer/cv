# Apollo marketplace and application updates

Design prepared September 16, 2026; reviewed October 3, 2026. The desktop updater
is now implemented and tested locally; see [the implementation reference](app-updates.md).
The broader marketplace and public rollout below remain a design, not a running
public marketplace or public update feed.

Confirmed user choices: host on a second Windows PC; only the owner publishes
initially, with additional creators possible later. The desired workflow is to
publish once and let customers discover, install, and update inside Apollo.

Implementation update, October 2, 2026: the second PC now has the local server
foundation described in [`server/README.md`](../server/README.md). Its ASP.NET
Core host and PostgreSQL database are bound to loopback and verified locally.
The next staging milestone now implements account/PKCE, owner-granted Auto Swing
leases, device transfer, diagnostic reports and support tickets. See
[operations](backend-operations.md) and [verification](backend-verification.md).
Marketplace resource delivery/updating, billing, public HTTPS, automatic Windows services
and off-machine backups remain future work; the commercial-launch design below
is not a claim that these parts are deployed.

## Requested launcher workflow — updated October 9, 2026

The owner wants a stable launcher/shortcut and a small update screen, with a
version number, one or two plain-language release-note bullets, download
progress, **Update**, and **Exit** at cold start. Users should not browse GitHub,
download ZIPs manually, or move application files themselves. If no update is
available, launch the installed app normally. If the update service is offline,
open the installed version unless a required update was already confirmed.
A saved requirement keeps startup blocked until updated or superseded by fresh
trusted metadata. Manual checks during an existing session retain **Later**;
the startup gate does not interrupt active work.

Apollo now uses Velopack 1.2.161 for replacement, with its own Qt presentation,
signed release verification and shutdown coordination. An isolated two-version
Windows upgrade/restart test passed locally. Clean customer-account validation
remains a public-release requirement. This first version uses full packages;
delta downloads remain future work. Models and user projects are kept outside
the replaced application files.

The proposed release workflow is:

1. Change code, update its reference and `CHANGELOG.md`, run relevant local
   checks, then commit/push the working branch and open/update its pull request.
2. Let `.github/workflows/verify.yml` build/test the desktop and backend and
   produce allowlisted artifacts. A source push does not publish an update.
3. After review, merge to main and use the successful main-commit artifacts in
   the existing owner-promotion gate. Add updater packaging and release signing
   here; never package the personal development installation.
4. Publish immutable artifacts to a beta feed, with one or two curated bullets
   derived from the changelog. Test download, clean shutdown, install/restart,
   settings migration and failure recovery before promoting those exact bytes.
5. Publish the signed stable release metadata last. Clients can then offer the
   update. The public web host holds downloads and signed metadata, not the
   release-signing private keys. Existing customer-release blockers still apply.

The local update UI, launcher integration, manifest signer and candidate packaging are implemented. Public hosting and production signing configuration are still pending.
## What was verified in Helios

Read-only directory and Windows version-resource inspection found:

```text
Desktop/
  Helios.exe                         "Helios Launcher", 406,808 bytes
  lib/HeliosUpdater.exe               "Helios Updater", 790,296 bytes
  versions/
    1.3.0.1/
    1.3.0.2/
    1.3.0.3/
      lib/HeliosApp.exe               application version 1.3.0.3
      plugins/
      sdk/
```

This establishes separate launcher/updater files and versioned application
directories. It does not establish how the launcher selects a release, whether
updates transfer individual files or binary patches, or whether failed launches
automatically roll back. `lib/helios-components.bin` exists; its private format
and contents were not examined. No reference code, libraries, assets, settings,
or private schemas are inputs to Apollo's implementation. The local evidence is
`artifacts/distribution-study/observations.json`.

Helios documents automatic checks after startup and a manual update action.
Its resource catalog supports public/restricted visibility, account access
grants, versioned content, and compiled controller-resource delivery. These are
workflow references, not evidence of its private updater implementation.
Sources: [installation](https://www.inputsense.com/products/helios/docs/installation/)
and [online resources](https://www.inputsense.com/products/helios/docs/plugins/utility/online-resources/).

## Proposed user experience

Apollo gets one **Resources** window with **Browse**, **Installed**, and
**Updates** tabs. Search and type filters distinguish CV scripts, models, GPC
scripts, and presets. Each resource shows its author, description, version,
compatibility, download size, and release notes. Its main action is **Install**,
**Update**, or **Open** as appropriate; restricted items explain required access.

Installation stages and verifies a package, then registers its location.
Running a script remains an explicit action. A model's Open action selects it
in the compatible vision profile. A GPC resource uses Apollo's existing slot
import flow and replacement safeguards; installing an item never silently
overwrites or activates a Titan slot. **Start vision** is a separate explicit
action that now equips bundled receivers in slot 3; see [script startup](script-startup.md).
Direct installation of downloaded compiled GBC packages still needs a supported
import policy. The current [independent GPC source compiler/programmer](titan-independent-toolchain.md)
must not be represented as a general marketplace bytecode installer.

**Check for updates** reports the available application version and release
notes. Download runs in the background with pause/cancel behavior as supported
by the selected updater. **Restart to update** is offered when ready. Applying
an app/runtime/resource update waits for dependent vision workers and hardware
programming to stop. Training and annotation jobs block application restart
until finished or explicitly stopped. Updates never auto-enable Titan output.

## Three independent distribution units

| Unit | Contents | Update behavior |
| --- | --- | --- |
| Application | Qt desktop, bridge, worker host, bundled API, notices | Versioned app release; restart to apply |
| Runtimes | Pinned Python and CV/CUDA, annotation, training dependencies | Install only required environments; preserve compatible previous versions |
| Resources | Individual scripts, models, presets, descriptions | Independently versioned packages; activate when their consumer is idle |

A UI change should not require downloading CUDA wheels or trained models.
User datasets, recordings, model training outputs, settings and edited scripts
live outside replaceable application files.

Suggested persistent storage (paths are Apollo design choices):

```text
%LOCALAPPDATA%/ApolloProject/Apollo/     existing settings/logs; preserve
%LOCALAPPDATA%/ApolloProject/Content/
  resources/<resource-id>/<version>/
  runtimes/<environment-id>/<version>/
  cache/downloads/
  receipts/                           installed hashes, versions, provenance
<user-selected project folders>/      datasets, recordings, trained models
```

The updater framework owns its application installation layout. Do not force
Helios's directory names onto that framework. Keep a stable internal product ID
independent of the displayed brand, so a later rename can preserve updates and
settings. Treat shipped resource versions as immutable; **Make editable copy**
creates user-owned content that an update cannot overwrite.

## Application updater implementation

**Velopack 1.2.161** is integrated through its native C ABI and has passed an
isolated update/restart test with Apollo's MinGW/Qt toolchain. Its packaging tool
produces an installer and update artifacts. The pinned tool runs using .NET 10
on the build PC; the customer desktop remains a native application. See the
[C/C++ integration reference](https://docs.velopack.io/getting-started/cpp).

The C/C++ documentation was checked again on October 3. It provides separate
check/download/apply-after-exit operations; Apollo must close through its normal
worker/job/programmer guards instead of calling `exit(0)` from an update button.
Initialize the updater before normal app startup as its SDK requires. Pin the
library and matching packaging-tool version together. The local tests cover
signature validation, interrupted downloads and version replacement. Public
deployment, clean-machine validation and failed-launch recovery remain separate.
Velopack can produce binary delta packages when a previous release is available,
and choose between deltas and a full package. Preserve earlier release artifacts
in the publishing pipeline. Its documented delta limit is 2 GB per individual
file, another reason to keep large models outside the app package. Exact savings
depend on the changed files; measure two real Apollo builds before claiming a
download size. See [delta updates](https://docs.velopack.io/packaging/deltas).

Production update requirements, to verify in the integration rather than assume:

- Authenticate release metadata and artifacts with pinned trust, expiration and
  monotonically increasing release metadata. Plain hashes in a replaceable JSON
  file are not publisher authentication. The current implementation uses the
  existing Windows CNG P-256 primitive with pinned build-time public trust.
  It is not a full [TUF](https://theupdateframework.io/) implementation; delegated
  roles and automatic root-key rotation are not implemented.
- Sign the Windows executables and installer. Keep release signing authority
  separate from the public download server and from license-signing authority.
  A web-server compromise must not be sufficient to sign an Apollo release.
- Download to staging, validate final bytes, and keep the current installation
  usable if a download is interrupted, disk space runs out, or validation fails.
- Test recovery from failed installation and failed startup. Do not claim the
  framework supplies application health rollback without implementing/testing it.
- Support beta and stable channels. Publish a new authorized release to recover
  from a bad version; do not disable downgrade protection to enable recovery.
- Preserve/back up settings before migrations. Recovery must also account for
  data written by the newer app, not just restore an executable.

These controls protect distribution. They do not make local scripts/models
impossible to extract or replace commercial licensing.

## Windows server responsibilities

The second PC hosts a catalog/account API, owner dashboard, database, and file
storage. Run the backend as a Windows service with a dedicated service account
and automatic restart. Keep publisher/admin access separate from customer
download access. A GPU is unnecessary for this hosting role; customers continue
running inference and Titan communication on their own PCs.

For an initial small deployment, local file storage can serve immutable package
objects. Hide that behind a storage interface so large downloads can later move
to object storage/CDN without changing resource IDs or installed file locations.
Home upload bandwidth, power and server availability determine capacity. Back
up both the database and referenced package objects to another machine/location
and prove a restore before depending on the service.

Use a domain and HTTPS. A named Cloudflare Tunnel is one candidate for exposing
the API without inbound router port forwarding, including when public addressing
is inconvenient; it supports a Windows service. This still exposes an application
that needs authentication and authorization. Assess current delivery limits and
terms before using it for large binary/model downloads; object storage is a
separate option. Sources: [public application tunnels](https://developers.cloudflare.com/tunnel/)
and [Windows service setup](https://developers.cloudflare.com/tunnel/features/locally-managed-tunnels/as-a-service/windows/).

The server is not part of the frame-processing loop. Marketplace failures must
not stall capture, inference or USB. A separately defined licensing lease/offline
grace policy governs paid access during outages; simply reaching the marketplace
must not be a per-frame requirement.

## Accounts, catalog, and publishing

Proposed records are accounts, publisher roles, resources, immutable resource
versions, artifact hashes/sizes, entitlements, installations, release channels,
and audit events. The owner's account is the only initial publisher. Creator
support can later add ownership/moderation without replacing package identities.
Paid checkout is a later integration; initial access grants can be owner-managed.

Desktop sign-in should use a system-browser flow with PKCE through a maintained
authentication implementation. No reusable server/admin secret belongs inside
Apollo. This follows [OAuth for native apps](https://www.rfc-editor.org/rfc/rfc8252).
The API must enforce access when issuing downloads; hiding a button is not access
control. Private downloads use short-lived authorization and must not be exposed
as unrestricted static paths. Expiring download permission does not revoke bytes
already downloaded; runtime licensing is a distinct feature.

An original resource manifest records:

- Stable resource ID, display name, resource version, type, publisher, description.
- Supported Apollo/API versions, OS/architecture, entrypoint, runtime and resource
  dependency versions, required devices, and declared capabilities.
- Artifact digest, size, authenticated signing identity, and release notes.

The current `src/plugins/catalog.h` manifest describes local discovery; it is not
yet a marketplace format or proof that native plugin execution is supported.
Reuse useful compatibility concepts while defining an independent package schema.

Owner workflow:

1. Choose a prepared script/model/preset or a built Apollo release.
2. Enter version, description and release notes; select public or restricted access.
3. Upload to a draft. Validate declared contents, compatibility, size and hashes.
4. Test the draft through the beta channel on a separate Windows installation.
5. Publish/promote the exact tested artifacts. Publish metadata last so clients
   cannot see a release whose files are still uploading.
6. Users see **Install** or **Update**. Track failures and retire a bad listing or
   issue a corrected release without overwriting already published artifact bytes.

Uploads and installation must not execute packages as a validation step. Reject
archive traversal, absolute/UNC paths, links/reparse points, Windows path aliases,
case-insensitive duplicate paths, and excessive expanded size. Download/install
alone does not run a Python script or DLL. Apollo's existing Python worker is a
separate process, not a sandbox; creator submissions require a review/trust policy.
Protected ENNX compatibility is not implied: Apollo would define its own resource
format and licensing if protected model distribution is added.

## Current implementation and remaining gaps — October 3

1. `tools/build.ps1 -Deploy` creates a runnable bundle, and
   `tools/package-verified.ps1` creates a commit-addressed staging ZIP, checksum
   and readiness manifest. `tools/package-updater.ps1` now turns that verified
   ZIP into a local Setup/full-package candidate; `apollo_sign_update` creates
   authenticated release metadata. Neither publishes or bypasses readiness.
   Deployment now includes Qt TLS plugins; clean-machine HTTPS remains an
   acceptance check rather than something to bypass.
2. CV still resolves a private Python runtime with a development-tree fallback.
   Annotation/training have their own environments. Portable, pinned runtime
   installation and clean-machine verification remain required; copying a
   development virtualenv is not a deployment solution.
3. Saved script/model paths can point inside `dist/Apollo` or the development
   tree. Migrate bundled selections to stable resource IDs/locations, preserve
   custom paths and migrate existing settings. Bundled resources must resolve inside the new installation after an update.
4. Release allowlists and sensitive-file rejection are now enforced. Preserve
   them when adding updater packaging. The owner development Auto Swing source
   is excluded from customer bundles; customer execution/promotion is explicitly
   blocked until the protected commercial engine is implemented.
5. The repository now implements account/PKCE, licensing, device transfer and
   support staging. The desktop update UI, signed feed validation and local
   install/restart path are implemented. Marketplace resource delivery, public
   hosting, production signing and automatic service hosting remain unfinished.
   See [the backend's implemented/missing scope](../server/README.md).

## Build order and acceptance

| Milestone | Deliverable | Acceptance evidence |
| --- | --- | --- |
| 1. Install/update foundation | Clean release staging, portable runtime resolution, HTTPS dependencies, pinned updater integration | Two builds install/update on a clean Windows account without the source tree; settings survive; tampered/interrupted updates leave the old app usable |
| 2. Owner catalog | Server + dashboard + Resources window; public/restricted resources | Owner publishes one real resource; a second PC installs it; unauthorized account cannot download restricted content; nothing executes on install |
| 3. Resource updates | Dependencies, installed receipts, compatibility checks, editable copies | Updating one CV script leaves datasets/models/user edits intact; no running worker or Titan slot is silently replaced |
| 4. Public operation | Domain/HTTPS, service recovery, signing, access management, backups | Real remote download; server restart and backup restore tested; outage behavior and licensing grace verified |
| 5. Later expansion | Additional creators, moderation, optional billing | Separate ownership roles and reviewed uploads; payment/access lifecycle tested before charging |

Before remote deployment we still need the server's Windows edition, an authorized
way to operate that PC, available storage/upload bandwidth, and a domain choice.
Those do not block preparing the local installer and update foundation. No domain,
hosting service, paid certificate, or subscription has been purchased; no public
listener, router rule, upload, or marketplace deployment was created by this study.
