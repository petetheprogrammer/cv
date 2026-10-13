# Apollo application updates

Updated October 11, 2026. A configured Setup installation checks for updates
before constructing the main window or starting hardware/capture controls.
A verified newer release shows **Update** and **Exit**. Update downloads,
verifies, installs and restarts; closing the window or pressing Escape exits
Apollo. The desktop also retains **Apollo → Check for updates** for manual
checks during a session. Development/ZIP copies do not automatically contact
a server. A missing feed configuration is explained in the manual update window.

This is a tested local updater, not a published customer release or running
public update service. The owner approved `updates-staging.sleetvision.com` for
private testing only. Cloudflare Zero Trust Free, owner-only Access, the separate
loopback service and connector JWT enforcement/routing are configured. Owner
browser manifest access was manually confirmed. Native authenticated HTTPS
support is now implemented with an application-local pinned Cloudflare helper;
see the verification record for actual interactive results. Customer-installer
acceptance remains pending. Microsoft publisher-signing integration is prepared,
but account enrollment/live signing and a production manifest key are not configured. Licensing
and marketplace resource downloads remain separate. See [staging host](update-host-staging.md).

The owner also approved implementation of an explicit unsigned **beta** channel.
It retains pinned manifest signatures and HTTPS without Windows publisher
signing. Packaging/publication and a separate beta origin mode are locally
implemented; hosting and real customer installation remain pending. Follow
[unsigned beta updates](unsigned-beta-updates.md) for this path. The historical
private/stable procedure below retains its original readiness limits.

## Customer behavior

1. Install using the generated Setup launcher once. Velopack owns the stable
   shortcut and installed `current/` directory. An existing development/ZIP copy
   is never overwritten by the in-app updater.
2. At cold start, every verified newer release requires **Update** or **Exit**.
   Apollo shows the version, brief notes and download progress. It restarts
   automatically after the user chooses Update and verification succeeds.
   If the check fails and no required update was previously confirmed, the
   installed app opens under its existing licensing rules. A saved requirement
   survives relaunch, network failure and metadata expiry: reconnect and retry,
   or exit. Failed downloads and verification do not open the main app. A new
   installed version satisfying the requirement can open offline. Fresh signed
   metadata with a newer sequence can supersede or withdraw a requirement.
3. During an already-running session, manual checks retain **Download update**,
   **Restart to update** and **Later**. Downloads run asynchronously; Cancel
   discards the partial download. No running session is forcibly interrupted.
   **Restart to update** is disabled while Titan programming, training, annotation
   or pitch collection is active. Apollo saves reviews, stops capture/vision,
   waits for the worker to stop, disconnects/disarms controller feedback, saves
   the layout and then hands replacement to the external
   updater. Failed saves prevent the restart. It does not terminate training to
   install an update. Controller output is not re-enabled on restart or on an
   unsuccessful apply. Dataset/training guards exist only in private Debug
   internal-tools builds; the updater does not reintroduce those customer panels.
4. The downloaded package replaces application files. Settings stay under
   `%LOCALAPPDATA%\ApolloProject\Apollo`; external model, project, dataset and
   calibration paths are retained. Built-in resources remain under the stable
   installed `current/` path. Do not store user data inside this replaceable
   application directory. Python/CUDA runtime distribution remains a separate
   commercial packaging milestone.

Updates can now [reuse unchanged cached vision-runtime package records](reusable-update-downloads.md)
and request only the missing bytes, with full-download fallback and complete
signed-package verification. Activation requires both a reviewed client release
and a range-capable update origin; this change is staged locally. Downloads still
start again after cancellation/relaunch; there is no partial-download resume.
Completed apply packages are kept in the application
data `updates/download-*` folder so the external updater can read them after
Apollo exits. They can be removed after a successful update with Apollo closed;
automatic cache retention is not implemented yet. A binary replacement failure
is handled by Velopack; Apollo does not claim automatic health-check rollback
after an otherwise successful install. Repair/reinstall with the same trusted
Setup is the recovery route for a broken launch. Do not delete user data.

## Trust and implementation

- `src/updates/release.*` verifies a pinned P-256 ECDSA release authority using
  the existing Windows CNG implementation. The private key is nonexportable and
  stays on the owner's signing PC, separate from licensing/device keys. Only
  its public SPKI is compiled into Apollo.
- The envelope contains base64 `payload` and a 64-byte raw ECDSA signature over
  `apollo-update-v1\n` followed by canonical compact Qt JSON. Payload fields:
  `schema=1`, `packageId=ApolloProject.Apollo`, `platform=win-x64`, `channel`,
  `version`, positive increasing `sequence`, Unix `published`/`expires`, one or
  two `notes`, and `artifact` (`fileName`, `url`, `size`, `sha256`, `sha1`).
  Manifest limit: 16 KiB. Package limit: 2 GiB. Metadata validity: at most 30 days;
  the signing tool defaults to 14 days. Refresh metadata with a higher sequence
  before expiry, even when the latest version is unchanged.
- Production requests require HTTPS and normal TLS validation. Redirects,
  credential-bearing URLs, traversal filenames, cross-product/channel metadata,
  old/conflicting sequences, expired signatures and version downgrades fail
  closed. Validated sequence/digest and clock high-water are saved in
  `updates.ini`. This guards network replay; it is not protection against an
  administrator modifying the application or deleting its local trust state.
- A required release's signed manifest and observation time are also saved in
  `updates.ini`. Startup verifies that historical observation against its saved
  sequence/digest to recover a pending requirement. Historical verification
  never authorizes installation: checking, downloading and applying still
  enforce current expiry and clock high-water. A fresh trusted check that finds
  no newer version removes the pending record. Damaged requirement records keep
  startup blocked until a fresh trusted check succeeds. Existing pre-feature
  sequence-only state has no recoverable required version; the first successful
  check records one. Private staging authentication failures follow the same
  offline policy; a previously confirmed update requires private sign-in again.
- Packages stream to `QSaveFile` with a signed size limit and SHA-256 check. The
  installer re-hashes off the GUI thread and holds a Windows file handle that
  denies writes/deletes until handoff. Metadata expiry is checked again before
  applying. SDK auto-apply-on-startup is explicitly disabled.
- `src/updates/installer.*` uses the maintained **Velopack 1.2.161 C ABI** from
  an executable-adjacent, SHA-256-pinned DLL, compatible with this MinGW app.
  The SDK only sees an Apollo-created local feed and a verified full package;
  it never chooses downloads directly from an unsigned network feed. Apollo
  does not rely on the SDK's existing-cache shortcut for package verification.
- The UI is `src/app/update_dialog.*`; `main.cpp` coordinates the live-work
  guards and shutdown. These controls are independent of script entitlement.
- Manifest signing is separate from Windows Authenticode. Local fixture Setup
  files are unsigned. Stable promotion retains Windows signing; explicit unsigned
  beta uses the separate procedure above. Both need a pinned HTTPS feed, release
  review and clean-machine
  validation. No anti-cracking guarantee is made.

## Build and local verification

`tools/bootstrap.ps1` includes the pinned SDK bootstrap. For an existing checkout:

```powershell
./tools/prepare-updater.ps1 -PackTool
cmake --preset windows-local -DAPOLLO_DEVELOPMENT=OFF -DAPOLLO_INTERNAL_TOOLS=OFF
cmake --build --preset windows-local --parallel 2 --target Apollo update_tests startup_update_tests update_fixture apollo_sign_update
ctest --preset windows-local -R '^app_(updates|startup_updates)$' --output-on-failure
./tools/test-updater.ps1
```

The packaging tool uses the installed .NET 10 runtime on the development/CI PC.
The C++ customer app does not acquire a .NET dependency. SDK, packaging tool and
DLL downloads are pinned by SHA-256 in `prepare-updater.ps1`; vendor header and
MIT license are retained under `third_party/velopack`.

The integration script packages a harmless fixture as 1.0.0 and 1.0.1, extracts
an isolated portable installation under `artifacts/`, creates a throwaway signer,
then exercises rejection of a corrupted download, cancellation, a restart
blocker, verification, a write-denying package lock, actual package
replacement and restart. A second isolated installation checks startup Exit,
an offline relaunch with a saved requirement, and Update → verified replacement
→ restart → normal startup on the new version. It compares settings/model
sentinels byte-for-byte in both installations.
It never opens the owner's hardware, settings or scripts. File URLs are allowed
only through the fixture's explicit test configuration, with no production
command-line/environment override. Evidence includes `summary.json`, update
window screenshots and the restarted version. The throwaway signing key is
deleted afterward. GitHub verification runs the same integration script.

Local unit coverage includes forged/expired signatures, replay, wrong product
and channel, insecure addresses, traversal, oversize/partial/corrupt downloads,
numeric versions and refusing updates on an unpackaged app. Startup tests cover
unknown outages, verified requirements, X/Escape/Exit, failed updates, expired
and damaged saved records, installed-version satisfaction and signed withdrawal.
Dataset Studio
tests check save-before-update and active annotation/recording guards. A clean
Windows user/machine, public HTTPS/CDN, Windows signature and customer runtime
installation still need separate release validation.

### Startup gate verification — October 9, 2026

The isolated PROX customer build (`APOLLO_DEVELOPMENT=OFF`, internal tools OFF)
compiled successfully. All 40 suites available in that checkout passed across
the full run and targeted reruns, including 42 startup-update assertions. The
desktop smoke/layout pair needs Qt's native Windows platform: an initial
offscreen run failed its geometry expectation, and the native rerun passed.
Optional Python runtime suites absent from this checkout are not included in
that count.

`tools/test-updater.ps1 -OutputDirectory artifacts/startup-update-final
-BuildDirectory artifacts/native-build -QtRoot <existing-Qt-root>` passed both
manual and startup 1.0.0 → 1.0.1 replacement/restart flows. Evidence includes
`summary.json`, `startup/startup-exit.json`, `startup/startup-offline.json`,
`startup/startup-apply.json` and screenshots of both startup screens. Settings
and model sentinels matched after each update. The fixture also caught and
verified the fix for an applying-state dialog close handler that prevented a
manual restart from exiting. Test signing keys were deleted afterward.

The owner's running Dataset Studio copy and its uncommitted changes were
preserved. That local copy has no desktop update feed configured and is not a
Setup installation; this source change does not activate a public desktop feed
or replace the running application. Activation requires a reviewed, configured
Setup release through the existing release process.

For the October 5 integration evidence and exact commands, see
[update verification](update-integration-verification.md). The previous installed
desktop bundle was left unchanged; candidate builds use isolated artifact folders.
No automatic Titan slot-selection changes from other branches were imported.

## Preparing an owner release

1. Review/merge the documented source change and use the successful main-commit
   artifact from `verify.yml`. Existing `prepare-promotion.yml` readiness gates
   remain mandatory. Customer readiness is currently **false**.
2. On the release PC, explicitly create/select a dedicated signing key:
   `build/apollo_sign_update.exe --key Apollo.Update.Release --public-key`.
   Record the PUBLIC SPKI. Keep the signing PC/key protected and backed by an
   agreed recovery/key-rotation plan; key loss requires a deliberate trusted
   migration/reinstall, not replacing the feed key remotely.
3. Build with the approved `APOLLO_UPDATE_URL` HTTPS manifest URL,
   `APOLLO_UPDATE_SPKI` public base64 SPKI and `APOLLO_UPDATE_CHANNEL=stable`.
   Increment the three-part CMake project version. These are build-time trust
   inputs, not editable settings or values read from downloaded metadata.
   `update-config.json` is a public packaging receipt, not runtime authority.
4. Run `tools/package-updater.ps1 -VerifiedArchive <Apollo-COMMIT.zip>
   -Commit <40-character-SHA> -Version <x.y.z> -Notes 'First change','Second change'
   -OutputDirectory <new-folder> -PrivateTest`. Optionally specify an isolated
   bundle with `package-verified.ps1 -BundleRoot <folder>` first. The current
   packaging implementation refuses non-private installers while commercial
   readiness is blocked. An optional Microsoft signing hook is documented in
   [Windows signing](windows-release-signing.md). It verifies the artifact receipt, rejects
   unsafe ZIP paths, owner development/internal-tool/loose controller bundles,
   requires the package version/channel to match the build
   and emits a **local candidate only**. Never package `dist/Apollo` from the
   owner's working development installation. Nothing is uploaded by this tool.
5. Future public workflow, NOT currently enabled: after approval and Windows signing, publish the immutable
   `ApolloProject.Apollo-x.y.z-stable-full.nupkg` at its final HTTPS URL. Sign its
   final bytes with `apollo_sign_update.exe --key Apollo.Update.Release
   --package <package> --version <x.y.z> --url <HTTPS-package-URL>
   --sequence <next-integer> --notes <notes.json> --out <new-manifest.json>`.
   The JSON notes file is an array of one or two short strings. Do not modify
   packages after signing the manifest. Publish the signed manifest **last**,
   using atomic replacement on the host. Keep prior immutable artifacts for
   recovery; never point customers at an untested rebuilt artifact.

For private staging, packaging and signing also accept `-Channel staging` /
`--channel staging`; compile the same channel into the client. A staging key/feed
must never be pinned into a public stable build. Create test keys only with the
`Apollo.AutomatedTest.*` prefix and delete them after disposable tests. Do not
create the production release key on the public-facing hosting PC. The metadata
signature does not make an unsigned Setup trusted by Windows. No instruction to
bypass SmartScreen or disable security software is part of this procedure.

### Private staging sign-in

Cloudflare browser cookies are not copied into Qt. A staging-only build pins the
public Access team/application audience alongside its feed and manifest key.
`tools/prepare-update-access.ps1` fetches Cloudflare's official 2026.9.3 Windows
helper and Apache license by pinned SHA-256. CMake checks/copies it only for a
configured private staging build; stable builds reject those Access options.

An automatic check never launches a browser. **Sign in for private updates**
explicitly runs the helper's supported browser login asynchronously, with a
three-minute limit and cancellation. This is owner-test download authentication,
not Apollo account/subscription sign-in. No Cloudflare service token is shipped.
The helper hash is checked before execution; its token output is captured only
in memory and never displayed/logged. The helper runs with an allowlisted child
environment and a fresh temporary USERPROFILE protected to the current Windows
user and SYSTEM. It does not reuse the owner's normal `.cloudflared` certificate
through that profile. Browser cache locations remain unchanged. Token/cache files are removed after helper exit, cancellation
or normal app shutdown. An abrupt process/PC crash can leave this ACL-protected
temporary cache until OS/user cleanup; do not include temporary profile folders
in support uploads. The installed tunnel connector is never invoked or changed.

Only the exact configured HTTPS origin receives `cf-access-token`. Redirects,
credential-bearing/query URLs and cross-origin packages are rejected; Qt cookie
loading/saving and authentication reuse are disabled. Expiry uses UTC plus a
monotonic deadline. HTTP denial/redirect requires explicit sign-in again. Local
JWT parsing checks bounds, issuer and audience; it does **not** verify the JWT
signature or grant script access. Cloudflare edge/connector verify authentication;
Apollo independently verifies the signed release and package hash. An outage or
cancel leaves the current installation untouched. No capture/USB loop participates.

The supported upstream flow is documented by
[Cloudflare](https://developers.cloudflare.com/cloudflare-one/tutorials/cli/).
For a real private HTTPS fixture test, use `tools/test-private-update.ps1` with
the previously published harmless fixture directory and public Access identifiers.
It uses the same controller/authentication/download code, requires user browser
login, writes bounded result evidence, and applies only an isolated fixture.
This does not prove customer Setup installation or Windows publisher signing.

The public static host only needs to serve HTTPS files without redirects.
Authentication/licensing can remain on the second Windows PC; the update feed
does not need to participate in capture, CUDA or controller processing.

Primary upstream references: [native C/C++ integration](https://docs.velopack.io/getting-started/cpp),
[packaging](https://docs.velopack.io/packaging),
[pinned release](https://github.com/velopack/velopack/releases/tag/1.2.161).
