# Self-hosted unsigned beta updates

For the locally staged reduction in repeat GPU-library downloads, see
[reusable update downloads](reusable-update-downloads.md). Activation needs a
reviewed client release and update-origin upgrade; full Setup files remain.

Implemented locally October 11, 2026 at the owner's request. This explicit beta
path needs no Azure subscription or Windows publisher certificate. Pinned
release-manifest signatures, HTTPS, artifact verification and owner release
review remain mandatory. The later [delivery preparation](desktop-delivery.md)
configures the selected Beta address, creates/selects its local nonexportable
signing key, and adds a separate desktop publication queue. Public hosting and
customer installation remain pending. Stable customer-readiness remains false.

## Customer behavior

Install Apollo Beta through Setup once. Later cold starts show **Update** or
**Exit** for a verified newer release. A failed check opens the installed version
only when no required update was previously confirmed. Running sessions retain
manual download/restart after active work finishes; no forced termination is
added. Settings stay outside replaced application files.

Existing development/ZIP/preview copies need the initial installation. Beta
only accepts beta manifests signed by its compiled authority; a server response
cannot switch it to stable/staging. Script licenses and revocation are unchanged.
No root certificate is installed. Windows can still warn about or block unsigned
executables; initial Run anyway does not approve all future versions.

## Prepare on the development PC

1. Choose the HTTPS feed and a dedicated beta update key, separate from lease,
   model-import and native-package keys. Use
   `apollo_sign_update.exe --key Apollo.Update.Beta --public-key` to create/select
   the nonexportable key. Keep it on the signing PC and establish recovery before
   distribution; key loss can require trusted reinstallation.
2. Build with `APOLLO_UPDATE_CHANNEL=beta`, `APOLLO_UPDATE_URL` ending in
   `/manifest.json`, and `APOLLO_UPDATE_SPKI` containing that public key. Leave
   `APOLLO_UPDATE_ACCESS_*` empty. Keep `APOLLO_DEVELOPMENT=OFF` and the existing
   licensing/package pins. Increase the three-part project version each release.
   Include these public settings in the exact reviewed verification build;
   `update-config.json` is a receipt, not runtime configuration.
3. After the owner authorizes CI, use its exact tested main artifact. Complete
   clean-PC runtime/installer acceptance before customer distribution. The local
   preview's Python runtime junction is not a distributable runtime.
4. Package, sign the final full package, then prepare an immutable publication:

   ```powershell
   ./tools/package-updater.ps1 -VerifiedArchive <Apollo-COMMIT.zip> `
     -Commit <full-tested-commit> -Version <x.y.z> -Channel beta -UnsignedBeta `
     -Notes 'Short release note' -OutputDirectory <new-candidate>
   ./build/apollo_sign_update.exe --key Apollo.Update.Beta --channel beta `
     --package <candidate/packages/ApolloProject.Apollo-x.y.z-beta-full.nupkg> `
     --version <x.y.z> --url <final-HTTPS-package-URL> --sequence <next-integer> `
     --notes <candidate/notes.json> --out <new-signed-manifest.json>
   ./tools/New-UpdatePublication.ps1 -UnsignedBeta `
     -CandidateDirectory <candidate> -VerifierPath ./build/apollo_sign_update.exe `
     -Manifest <new-signed-manifest.json> `
     -Package <candidate/packages/ApolloProject.Apollo-x.y.z-beta-full.nupkg> `
     -Installer <candidate/packages/ApolloProject.Apollo-beta-Setup.exe> `
     -OutputDirectory <new-publication>
   ```

The beta package gate rejects private Access settings, owner/internal tools,
readable Apollo Python, plaintext models, key vaults and loose controller files.
`-UnsignedBeta` cannot combine with `-PrivateTest` or Windows signing options;
there is no silent fallback from failed publisher signing. Candidate readiness
remains false; the separate explicit beta path does not bypass stable promotion.

Publication checks candidate package/Setup hashes, version, notes, channel and
compiled feed. The artifact URL must be beside the compiled manifest URL. It
verifies the signature with the compiled pin before and after copying. Only
manifest, full package and Setup are indexed; no keys or candidate internals.
Outputs are immutable. Metadata expires after 14 days: refresh with a higher
sequence before expiry, even when the application version is unchanged.

## Host activation remains pending

The origin accepts `schema:2, privateTest:false, unsignedBeta:true` only with
`allowUnsignedBeta:true` in its protected config. Existing private mode accepts
only private publications. The origin binds loopback and serves indexed GET/HEAD
files only. No owner, upload, licensing, model-key or arbitrary file routes exist.

Publish the host executable on the development PC from the reviewed commit:

```powershell
dotnet publish server/Apollo.UpdateHost -c Release -r win-x64 --self-contained true `
  -maxcpucount:2 -p:RestoreLockedMode=true -p:DebugType=None -o <verified-host-app>
```

After release review, one administrator setup on the host installs the separate
`SleetVisionUpdateBeta` service as LocalService, using those verified binaries:

```powershell
./server/scripts/Install-UpdateHost.ps1 -UnsignedBeta `
  -PublishedApplication <verified-host-app> -PublicationDirectory <publication> `
  -Root <new-host-directory> -Port <unused-loopback-port>
```

Beta mode refuses host-side builds. It preserves the existing private service
and makes no DNS, tunnel, backend, database or license changes. A separately
approved HTTPS route must expose only indexed file endpoints, keeping health
private and preserving Access on the private updater. A feed in a URL subfolder
needs that prefix stripped before this origin; hostname-root feeds need no rewrite.

For subsequent releases, validate a fresh publication using the installed origin's
`--check` and a temporary config, then review the configuration switch and restart
only the beta update service. Retain the previous config/publication for recovery.
The [separate desktop agent](desktop-delivery.md) now automates this reviewed
switch after its one-time installation; backend deployment still does not
distribute desktop updates. Public HTTPS, host service
installation and real customer downloads require live acceptance.

## Local evidence

- Two C++ suites passed for update signatures/channels and startup behavior.
- 55 packaging/signing/publication checks passed, including actual native
  signature verification and altered package/Setup, wrong pin, unsafe feed,
  cross-channel, notes/version and receipt rejection.
- The actual beta packaging command produced an unsigned Setup/full package
  using a harmless fixture and all 23 source-checked compiled Apollo modules.
  Four local workflow-policy checks passed; no GitHub workflow was dispatched.
- 22 origin checks passed. Real isolated HTTP launch/downloads and process
  restart passed with no backend/owner exposure. No Windows service was installed.
- A real unsigned beta fixture updated 1.0.0 to 1.0.1 and restarted, preserving
  user-data sentinels. Corruption, cancellation, active-work guard, package locking,
  cold-start Update/Exit and saved requirements during an outage passed.

Fixtures use inert data and disposable signing keys, removed after tests. They
do not prove full Apollo installation, customer runtime or physical gameplay.
CI coverage is prepared, not run/pushed. See [model protection](model-and-python-protection.md)
for the separate encrypted-model activation steps.

### CI publication compatibility follow-up

`New-UpdatePublication.ps1` explicitly loads the executing engine's inbox Utility
module. This keeps `Get-FileHash` and JSON commands available when Windows
PowerShell is launched through Python from PowerShell 7, without changing module
paths or bypassing integrity checks. The publication suite now verifies both
ordinary and restricted module lookup and checks each rejection's expected reason,
so an unavailable command cannot make a negative test pass. All 33 checks passed
locally; the full CI rerun remains required before merging.
