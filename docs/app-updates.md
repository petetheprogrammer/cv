# Apollo application updates

Implemented locally October 3, 2026. The desktop now has **Apollo → Check for
updates**, a compact update window, one or two release-note bullets, download
progress, **Download update**, **Restart to update**, and **Later**. A packaged
installation checks once after launch; development copies do not automatically
contact a server. A missing feed configuration is explained in the window.

This is a tested local updater, not a published customer release or running
public update service. No production signing key, public URL or TLS host has
been chosen. Licensing and marketplace resource downloads remain separate.

## Customer behavior

1. Install using the generated Setup launcher once. Velopack owns the stable
   shortcut and installed `current/` directory. An existing development/ZIP copy
   is never overwritten by the in-app updater.
2. Apollo shows the available version and brief notes. Downloading is optional
   and runs asynchronously. **Later** dismisses the window; **Cancel** stops a
   download and discards the partial file. A failed check/download leaves the
   current installation usable under its existing licensing rules.
3. **Restart to update** is disabled while Titan programming, training, annotation
   or pitch collection is active. Apollo saves reviews, stops capture/vision,
   waits for the worker to stop and then hands replacement to the external
   updater. Failed saves prevent the restart. It does not terminate training to
   install an update. Controller output is not re-enabled on restart.
4. The downloaded package replaces application files. Settings stay under
   `%LOCALAPPDATA%\ApolloProject\Apollo`; external model, project, dataset and
   calibration paths are retained. Built-in resources remain under the stable
   installed `current/` path. Do not store user data inside this replaceable
   application directory. Python/CUDA runtime distribution remains a separate
   commercial packaging milestone.

Downloads currently start again after cancellation/relaunch; there is no byte
resume or delta download. Completed apply packages are kept in the application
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
  files are unsigned. A public release still needs the chosen Windows signing
  workflow, pinned HTTPS feed, release-readiness approval and clean-machine
  validation. No anti-cracking guarantee is made.

## Build and local verification

`tools/bootstrap.ps1` includes the pinned SDK bootstrap. For an existing checkout:

```powershell
./tools/prepare-updater.ps1 -PackTool
cmake --preset windows-local -DCMAKE_BUILD_TYPE=Debug -DAPOLLO_DEVELOPMENT=ON
cmake --build --preset windows-local --parallel 2 --target Apollo update_tests update_fixture apollo_sign_update
ctest --preset windows-local -R '^app_updates$' --output-on-failure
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
replacement and restart. It compares settings/model sentinels byte-for-byte.
It never opens the owner's hardware, settings or scripts. File URLs are allowed
only through the fixture's explicit test configuration, with no production
command-line/environment override. Evidence includes `summary.json`, update
window screenshots and the restarted version. The throwaway signing key is
deleted afterward. GitHub verification runs the same integration script.

Local unit coverage includes forged/expired signatures, replay, wrong product
and channel, insecure addresses, traversal, oversize/partial/corrupt downloads,
numeric versions and refusing updates on an unpackaged app. Dataset Studio
tests check save-before-update and active annotation/recording guards. A clean
Windows user/machine, public HTTPS/CDN, Windows signature and customer runtime
installation still need separate release validation.

Local verification for this revision: all nine selected CTest suites passed
(`app_updates`, `licensing`, `titan_script_start`, `cv_window`, `dataset_studio`,
`training_panel`, `workspace_layout`, `desktop_smoke`, `layout_restart`), plus
the isolated update integration. The installed owner executable was refreshed
without replacing its scripts. GitHub runs the broader suite on the pull
request; local results are not a claim that remote CI has finished.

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
   -OutputDirectory <new-folder>`. It verifies the artifact receipt, rejects
   owner development bundles, requires the package version to match the build
   and emits a **local candidate only**. Never package `dist/Apollo` from the
   owner's working development installation. Nothing is uploaded by this tool.
5. After approval and Windows signing, publish the immutable
   `ApolloProject.Apollo-x.y.z-stable-full.nupkg` at its final HTTPS URL. Sign its
   final bytes with `apollo_sign_update.exe --key Apollo.Update.Release
   --package <package> --version <x.y.z> --url <HTTPS-package-URL>
   --sequence <next-integer> --notes <notes.json> --out <new-manifest.json>`.
   The JSON notes file is an array of one or two short strings. Do not modify
   packages after signing the manifest. Publish the signed manifest **last**,
   using atomic replacement on the host. Keep prior immutable artifacts for
   recovery; never point customers at an untested rebuilt artifact.

The public static host only needs to serve HTTPS files without redirects.
Authentication/licensing can remain on the second Windows PC; the update feed
does not need to participate in capture, CUDA or controller processing.

Primary upstream references: [native C/C++ integration](https://docs.velopack.io/getting-started/cpp),
[packaging](https://docs.velopack.io/packaging),
[pinned release](https://github.com/velopack/velopack/releases/tag/1.2.161).
