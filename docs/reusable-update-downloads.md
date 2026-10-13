# Reusing the installed vision runtime during updates

Implemented locally, October 12, 2026. This source change is not a published
desktop release or an installed update-origin upgrade.

Owner exception recorded October 12: publish Beta 0.4.3 from a locally built and
verified package, and merge with `[skip ci]`. The owner will open the host session
for the one-time publication/origin upgrade. This overrides the normal CI path
below for this release only; no CI result may be fabricated, and the automatic
publisher/agent verification rules remain unchanged. Use the final local release
receipt and pinned hashes, preserve rollback state and verify the public route
before declaring publication complete.

Apollo can avoid downloading unchanged GPU libraries on every update. It uses
the existing installed package cache to reconstruct the next complete signed
release package, then passes that verified package to the existing installer.
New customers still download the full Setup once. Script licenses, model-key
authorization and installed runtime locations stay unchanged.

## Behavior and compatibility

- Find the installed version's full package in Velopack's `packages/` cache, or
  a retained successful `updates/download-*` stage for that version. Discovery
  is bounded and rejects redirected paths. No customer files are deleted.
- Read the target ZIP directory through HTTPS byte-range requests. Reuse only
  large, unchanged compressed records under `lib/app/python-runtime/`. Download
  changed records and all other package bytes from the exact signed package URL.
- Check the reconstructed package's complete size and SHA-256 against the
  verified manifest before committing it. The installer independently verifies
  and locks the complete package before preparing/applying the update.
- Cancellation discards the partial file. Missing cache, unsupported ZIP layout,
  changed compression, damaged cache, failed ranges or a reconstruction checksum
  mismatch fall back to the ordinary signed full download. A failed full download
  leaves the installed version intact and retains any required-update gate.
- HTTP redirects are not followed and TLS verification is not bypassed. Private
  staging requests retain their same-origin authorization. A server that ignores
  Range is detected at response headers, without first accepting its full body.
- Old clients can still fetch the same full package. No manifest schema, trust
  pin, publication artifact, release approval, public path, native script
  descriptor or license migration is needed.

This reduces **customer update network traffic**. It does not reduce the first
Setup download, full release upload/storage, installed runtime footprint or disk
space required to reconstruct/unpack an update. Dependencies that actually change
still download again. Cache retention/cleanup and interrupted-download resume
remain separate work. There is no independently executable shared runtime or new
DLL/plugin compatibility interface.

## Activation after review

1. Run owner-authorized CI and merge the verified source through the existing
   review workflow. This local implementation has not started CI.
2. Upgrade the update-origin service to the reviewed `Apollo.UpdateHost` build.
   Its immutable publication now supports single GET byte ranges (206), exact
   Content-Range/length, strong hash ETags and 416 for invalid/multiple ranges.
   HEAD remains full metadata; old full GETs and route restrictions are preserved.
   The desktop publication agent does **not** automatically replace this service's
   pinned executable. Use a separately reviewed service upgrade; do not rerun an
   installer over existing protected configuration or assume a backend API
   deployment updates the download origin.
3. Verify 206 byte ranges and full hashes through the actual public HTTPS route
   from PROX. No new DNS/ingress path is required, but an intermediary that strips
   ranges causes full-download fallback. Public-route acceptance remains pending.
4. Publish a newly versioned, CI-tested Apollo containing this client change via
   the existing owner approval process. Existing clients need that first update
   in full; subsequent updates can reuse their cached runtime. Leave the current
   published version and customer acceptance installation untouched meanwhile.

## Local verification

October 12 local results: all four targeted CTests passed (including 14 new
downloader scenarios), all 38 update-origin tests passed, and the isolated Beta
Windows updater completed its full-download/startup tests plus five TLS reuse,
cancel, fallback and apply/restart scenarios. The ignored-range fallback also
passed five consecutive repetitions after correcting the test server's TLS
connection lifetime. GitHub CI and public-route acceptance have not run for this
change.

- Native downloader tests exercise byte reconstruction, changed dependencies,
  corrupt cache, wrong signed hash, malformed/unsupported ZIPs, unsafe names and
  cache links, ignored/invalid ranges, redirects, truncated responses and cancel.
- Update-host tests cover exact/full/partial bytes, suffix/open-ended ranges,
  invalid/overflow/multiple ranges, If-Range, HEAD, concurrent reads and existing
  private-route/method/immutability boundaries.
- `tools/test-updater.ps1` runs harmless isolated Windows packages through the
  real controller and Velopack install/restart path. The reuse phase uses verified
  loopback TLS with an ephemeral test CA trusted only inside the fixture process;
  no Windows root-store changes, customer app execution or live feed mutation.
- Optional full-size evidence:

  ```powershell
  python tests/integration/package_reuse.py --fixture build/package_reuse_fixture.exe `
    --base <old-full.nupkg> --target <new-full.nupkg> --output <isolated-output.nupkg>
  ```

  The actual 0.4.1 to 0.4.2 package comparison reconstructed all 2,127,297,384 bytes
  with SHA-256 `c2b63b064df6cdd73e708eca301424af765289c5ce45210a319d7aeca0533a30`.
  It reused 2,083,889,320 bytes and transferred 44,180,952 bytes over 68 range
  requests, including metadata: approximately **97.9% less download traffic**.
  This was a local reconstruction test, not evidence that those old client
  versions already support reuse or that the public origin serves ranges.
