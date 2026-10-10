# Licensed native MLB execution

For the October 10 expansion to separate Aim Engine and Auto Green licenses,
native decisions, measurement-only adapters and deployment requirements, see
[separate script licenses](licensed-products.md). The MLB package identity below
is preserved.

Local implementation update, October 9, 2026. This is not a production release
or evidence of verified live gameplay. See the local validation and remaining
checks below. No GitHub push, CI run or host deployment is part of this change.

## Runtime and trust boundary

The customer MLB adapter now emits bounded `APBD/1` ball and rectangle
measurements. GPU inference stays in the existing supervised Python worker.
Calibrated contact prediction, pitch identity, scheduling, cooldown, cancellation,
and PCI decisions are compiled into `src/mlb/` and linked statically into Apollo.
No callable engine DLL, Python timing implementation or source helpers are
installed in a customer bundle. The raw adapter cannot emit a native swing
through the customer MLB route: precomputed `APSW` packets are rejected there.
Free/custom scripts and their existing output profiles are unchanged.

`ProtectedExecution` is the mandatory native entry point. Before running it:

1. Verify a signed package with the build-pinned publisher public key.
2. Require its descriptor to exactly identify this compiled implementation.
3. Verify a server-signed run lease for that package, registered PC and device key.
4. Independently open `Apollo.DeviceIdentity.v1` and prove possession of its
   nonexportable CNG key with a fresh random signature challenge. Supplied device
   strings cannot substitute for that proof.

Every frame checks UTC and monotonic lease expiry inside the native boundary.
Network, file and CNG operations stay outside that processing path. Expiry,
sign-out or hard authorization denial stops the vision job and cancels queued
Titan feedback. Renewal cannot resurrect a stopped session or rearm the checkbox.
The original receiver identity, 75 ms freshness checks, revisions, one-action
schedule and bounded button pulses remain in force.

The native implementation is built into the executable, rather than loaded from
an external package DLL. The signed package payload is a canonical descriptor
containing engine/input/output identities and a SHA-256 fingerprint of the native
implementation sources. Updating that implementation requires a newly signed
package and a matching release registration on the licensing server. No DLL is
loaded from writable package paths. This descriptor is not an encrypted model.

## Package creation and registration

The container format remains `APKG1\0`, big-endian manifest length, canonical
manifest, P-256/P1363 signature and payload. The signature domain remains
`apollo-package-v1\n`. Publisher trust uses `APOLLO_PACKAGE_SPKI`; lease trust
uses the independent `APOLLO_LEASE_SPKI`. Neither key is trusted from the package
or server response. Maximum container size remains 32 MiB.

`apollo_sign_package` is a development tool and is not installed with Apollo.
It creates a nonexportable Windows publisher key named `Apollo.Package.*`, prints
only its public key, and signs the descriptor built into that exact build:

```powershell
./build/apollo_sign_package.exe --key Apollo.Package.AutoSwing.v1 --public-key
./build/apollo_sign_package.exe --key Apollo.Package.AutoSwing.v1 --version VERSION --out NEW-PATH.apkg
```

Configure the customer build with that public key and the existing HTTPS issuer
and lease public key. Keep `APOLLO_DEVELOPMENT=OFF`. Place the signed container
at `packages/auto-swing.apkg` beside the executable. A new output file is required;
the signing tool refuses to overwrite an existing package.

The server must register the exact container SHA-256 as a non-retired
`ResourceRelease` for `auto-swing` before `/api/leases` will authorize it. A menu
entitlement alone does not register a release. Registration must preserve existing
accounts, assignments, keys and entitlement expiry dates; do not grant extra days
as a workaround for registering a package. The host session subsequently reported
successful Beta registration of the local test package, with accounts and
entitlements preserved. PROX checked that its package matches the supplied hash.
The user subsequently completed licensed startup and enabled Auto Swing through
the normal customer UI; local events confirm that transition. No lease token was
extracted and no server database was queried from PROX. Gameplay timing still
requires acceptance. Package
delivery/CDN and automatic model downloads remain separate work.

## Licensed MLB menu and setup

The desktop **Account** window contains sign-in and license controls directly,
including a confirmed license move only when another PC owns access. Its previous
Support tab, ticket actions and Privacy & device details dialog have been removed;
customer support is handled in Discord. Device identity, observed-IP recording,
accepted technical-profile collection and consent enforcement are unchanged.
Browser privacy controls remain available. This build cannot clear an existing
local sharing withdrawal through the UI; it never silently re-enables sharing.
Existing server ticket records are preserved.

The existing short-lived, nonce-bound menu capability remains separate from run
leases. Opening the menu does not start capture or change another selected script.
The explicit **Start MLB vision** action checks execution authorization, selects
MLB, starts the selected capture source if idle, and starts vision. Automatic
controller output remains off until the user enables it.

The checkbox now reports native authorization/setup problems in addition to model,
calibration, capture and Titan requirements. Choose a ball/baseball model and a
reviewed contact-size calibration matching the model, camera, detection mode,
resolution and button. Models and existing `apollo.swing-contact/1` calibrations
retain their current format. Models remain local ONNX files in this version;
model encryption or extraction resistance is not claimed.

Without a calibration, licensed detection and native tracking preview remain
available, but swing and PCI output cannot be armed. An opt-in
`APOLLO_SWING_DIAGNOSTICS` directory records raw images on a bounded background
queue and native measurement rows, alongside existing native button logs. Slow
disks drop diagnostic images rather than blocking inference. Recording is limited
to four minutes and 4 GiB of raw JPEG evidence. These local files are never
included in source control or releases. The existing owner review tool can use
the native vision log and physical button log to build a calibration; it still
requires three genuinely reviewed Good/Perfect contact events, never fabricated
sample values or a guessed default timing profile.

## Local evidence and remaining acceptance

- Native scheduling/PCI parity: 61 synthetic and recorded-pitch scenarios,
  2,189 matching frame decisions against the existing calibrated reference.
- Native authorization tests cover missing/menu/copied/expired leases, local key
  possession, wrong implementation, monotonic expiry, stop, and rejection of
  precomputed Python swing output.
- Local licensing, controls, CV-window, protocol and detection tests passed.
- The selected Retro camera model initialized CUDA on PROX; 20 inference passes
  on a repository image had a 10.2 ms median and 14.4 ms maximum. This is a GPU
  loading/timing check, not evidence that those frames tracked a pitch or that
  gameplay works. That particular image yielded no ball detections.
- The USB backup contained the original v4 model's reviewed timing/PCI profile.
  Its model fingerprint matches the restored local v4 manifest exactly. Native
  and reference validators accepted it at 1920x1080 with focused detection and
  Cross/X. At the user's request, a separate test profile restores that model,
  calibration and saved swing settings. The active installation is untouched.
  A second CUDA check of v4 measured a 9.9 ms median over 20 passes, again with no
  ball detections on that repository image and no controller output.
- Eight relevant local CTests passed after the final native change, and the
  separately staged app passed its disconnected desktop smoke check. It uses
  customer licensing (`APOLLO_DEVELOPMENT=OFF`) while retaining PROX's internal
  Dataset Studio tools; it is not a retail installer or CI-verified artifact.

`commercialEngineAvailable=true` reports compiled implementation presence.
`customerReleaseReady=false` remains explicit. Host registration and normal client
startup/enablement have been confirmed through the host report, local package
check, user observation and application events. Current-hardware calibration
validation, actual pitch output and gameplay acceptance are still required. Independent security
review and paying-customer release acceptance have not been completed.

Native compilation and licensing do not make customer-controlled computers
unpatchable. The historical owner prototype remains in the private source tree
for regression comparison; an existing copy cannot be retroactively made secret.
Owner Debug builds may retain it, while customer bundles keep their source
allowlist. Tests exercise the boundary, not an unbreakable DRM claim.
