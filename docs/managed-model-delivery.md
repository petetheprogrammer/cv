# Server-assigned customer models

Implemented locally for candidate 0.4.15. This document is not a claim that the
backend or customer update has been deployed. Existing 0.4.14 clients continue
using their bundled encrypted model and the unchanged model-key endpoint.

The host stores immutable model versions in
`Storage:ArtifactRoot/model-delivery/versions/<id>`. Its private
`assignments.json` maps each `product/target` to one version. The private owner
Models dashboard selects a staged version after validating every file hash and
the existing unrevoked model-key registration; it records the requested owner
selection in the audit log. No database migration or new signing key is needed.
Assignment changes are atomic and require no backend restart. Install the new
backend once before distributing a managed-model customer build.

At each explicit Start vision, the current licensed device asks
`POST /api/models/assignment` for Auto Swing's `default` target or Aim Engine's
selected game target. The API uses
one-use device proof and the same policy acceptance, active assignment,
entitlement, package and unrevoked run-lease checks as model-key retrieval.
The signed ES256 `apollo-model+jwt` response binds the issuer, device/key,
request nonce, short expiry, full file inventory and minimum client version.
Its distinct audience/type cannot authorize script execution. There is no
offline fallback to an old cached assignment when the server denies a load.

The Qt client downloads only inventory-listed `.ennx` and public `.json` files
over the compiled licensing issuer's HTTPS origin; it does not accept alternate
URLs, follow redirects, send account tokens on downloads, or disable TLS checks.
Files are streamed to atomic temporary outputs with exact lengths and SHA-256.
Cache paths reject links/junctions/traversal, duplicate names and unbounded
inventories. Ciphertext/header/manifest identity is checked before equipping.
Downloads show file/percentage progress in the existing cancellable startup UI.
Each transfer has an inactivity timeout and preparation has a ten-minute bound.
Inference and native timing/output remain on the customer's PC.

Cache replacement waits until vision was stopped and the newly selected model
actually reports loaded with a fresh frame. Only then does Apollo prune old,
owned content-addressed directories for that product/target. It deliberately
keeps no local rollback library. An interrupted/corrupt/denied replacement does
not delete the previous working files. Unknown files or redirected directories
are not recursively removed; OS/file-sharing failures can also prevent cleanup.
This is normal file cleanup, not secure erasure or a guarantee that an authorized
user cannot copy a model/key from memory. Host release history remains available
for owner-directed reassignment/redownload.

Models and per-camera/transport/button calibration files travel as one signed
inventory. Hosted timing baselines apply only to an exact matching model and
context without replacing compatible user tuning or arming output. Apollo-owned
calibration copies/settings remain separate from encrypted-weight cleanup.
Customer model selection is automatic; owner Dataset Studio/development model
selection remains available. Customer builds default to
`APOLLO_MANAGED_MODELS=ON`; internal/owner development builds retain local models.
The distribution policy records the mode. Release staging still verifies reviewed
MLB inputs but does not copy weights into managed customer installers.

Current customer integration handles Auto Swing's owner-selected `default` and
Aim Engine's named game targets. The current
Auto Green color/meter tracker needs no neural model and has no download step.
Register a reviewed encrypted Aim Engine model before distributing a managed
client for that script; an unassigned script reports an explicit error.

## Aim Engine game selection

Managed customer controls replace **Detection model** with **Game**. Opening the
controls or pressing Refresh obtains `GET /api/models/games?clientVersion=...`
over the compiled issuer with the existing bearer authentication. This bounded
list contains only the names/targets of assigned, registered, unrevoked Aim
Engine versions compatible with that client. Staged but unassigned versions,
the old `default` target, other scripts, keys, file paths and inventories are
not exposed by discovery. One unavailable game does not hide healthy games.
The list is metadata, never a license or model-key authorization.

Selecting a game restores its saved tuning and, while the controls are open,
requests the normal Aim Engine run lease and signed assignment to prepare its
encrypted files. This does not start capture, decrypt the weights or arm aiming.
Matching cached files are hash-verified and reused; missing/corrupt files are
downloaded with progress. Start vision rechecks the current host assignment so
an owner model update is not missed because a game was prepared earlier. A failed
check never silently falls back to another game or an old assignment. Switching
games during preparation cancels stale work; switching is locked during vision
startup/running, and a late catalog reply cannot change the running game.

Settings live under `aim/games/<target>/`; lead/smoothing retain distinct Titan
and Remote Play values within each game. Existing global tuning is copied once
into `overwatch`, leaving the original owner/local settings intact. A new game
gets independent defaults (including team-color filtering off), and output always
starts disarmed. The last selected game is restored when still available. A
removed game clears selection instead of silently choosing a different game.
Cache cleanup removes older versions of that game after successful load; the
current version of another game remains cached for quick switching. There is
no customer version picker or deliberate rollback library.

Add games without a desktop update by preparing an `aim-engine` version with a
stable target such as `overwatch` or `bo7`, and `--game-name "Overwatch"` or
`--game-name "Call of Duty: Black Ops 7"`. Register/stage it, then assign its
version through the private Models dashboard. Keep the target stable when
replacing the model so customers retain their settings. The optional
`displayName` is public metadata in the signed bundle; old MLB bundles without
it remain valid. The dashboard shows the friendly name and target.

This selector is implemented locally; there are no live Aim game assignments
claimed by this change. The earlier staged MLB bundle remains unassigned and
production is still on its existing backend/client version.

## Preparing and assigning a version

On PROX, use `tools/prepare-model-delivery.py` with the public inference manifest,
its encrypted sibling, script product, target, unique ID/version and minimum
client. Add matching public calibrations as `--calibration context=file` and
their default adjustments with `--timing context=milliseconds`, for example
`strike-zone-2-titan-1=-35`. The tool refuses private training paths, plaintext
weight delivery, cross-product headers and cross-model calibrations. It copies
an explicit inventory, never an owner vault or source-directory contents.

Transfer that prepared folder through private SSH. On the host, run
`server/scripts/Install-ModelVersion.ps1 -PreparedVersion <absolute-folder>
-ArtifactRoot <existing-storage-folder>`. It checks hashes, stages an immutable
version atomically and never activates it or restarts a service. Use the private
owner dashboard at `/owner/models` to select the version after the updated backend
is installed. Existing wrapped-key registration is a separate prerequisite;
neither staging nor assignment issues licenses or changes customer entitlements.
The encrypted downloads use `/api/models/files/<id>/<name>` on the existing API
hostname, so no R2, new DNS hostname or public owner route is required.

Preserve the host's protected database and ASP.NET key-ring backups. Model-key
revocation blocks future key requests, not an already extracted/loaded model;
existing lease checks continue to stop controller output on lost authorization.

## Validation

Focused local checks cover real disposable-PostgreSQL API authorization,
cross-product denial, proof replay, revocation, owner/CSRF checks, registration,
file corruption, inventory-only GET/ranges, real ES256 signatures and the native
cache's corrupt/redirect/cancel/reuse/replacement behavior. Startup fixtures check
that the post-preparation model path reaches the worker; calibration fixtures
check defaults, preserved tuning and idempotent startup polling. Preparation
fixtures check private/plaintext exclusions and exact hashes. Full clean local
Release verification, host installation and real customer loading remain
separate gates; report their receipts rather than assuming a focused pass proves
deployment or gameplay.

November 6 preparation: the 10,782,106-byte MLB ciphertext/public metadata bundle
`mlb-retro-v4-20261106` was staged and checksum-verified on the existing host.
It includes Retro Titan/Cross and Remote Play/Cross baselines and the separate
experimental Strike Zone 2 Titan/Cross baseline. Assignment was not activated;
the existing backend, licenses and service processes were unchanged. Focused
checks passed 21 backend/model-key cases, four native suites, six preparation and
host-staging fixtures, six legacy/managed distribution fixtures and 17 local-plan
fixtures. A real ASP.NET assignment signature also passed the C++ verifier.
These are development checks; fresh complete release verification is still needed.

The first complete local release run (`261106134201-717a50`, source `e7088f6`)
stopped in the Python stage: Windows PowerShell inherited the parent's module
search path and could not find `Get-FileHash` in the model-staging fixture. The
staging script now explicitly imports its own engine's built-in Management and
Utility modules. A foreign-module-path regression checks real staging, while
corruption and immutable-version fixtures require their specific rejection
messages instead of accepting any nonzero exit. Global PowerShell settings and
all integrity checks remain unchanged. The failed run remains failed; it produced
no releasable candidate and did not deploy or activate anything on the host.

The corrected staging/distribution checks passed all 15 cases under the same
PowerShell 7 → isolated Python → Windows PowerShell launch chain, including the
foreign-module-path fixture and specific corruption/immutability denials. This
focused rerun is recorded separately at
`artifacts/verification/model-staging-module-fix`; it does not relabel the failed
release run or replace a fresh complete release verification.

The next complete run (`261106142623-51691c`, source `313d94c`) passed 2,109
Python tests (five optional skips), all 96 CTests, all 300 backend tests, installed
updater acceptance and the existing lease/menu signature contracts. The final
model-contract executable was launched from `build/` without its Qt DLLs and
exited before main with `0xC0000135`; this was a runtime-packaging failure rather
than a model-signature denial. Both contract executables are now packaged with
their runtimes and launched from that package. The fixed boundary passed 24
focused packaging/plan checks, plus both real ASP.NET contract verifiers launched
from an unrelated directory with a system-only PATH. The failed run remains
failed; full release verification and production activation remain separate.

The corrected pre-selector candidate `02446be` passed complete local Release
verification (`261106144322-d132ea`): 2,112 Python passes/five optional skips,
96 CTests and 300 backend tests. Those artifacts predate the game selector and
are not verification of this new change.

Game-selector focused validation passed 24 real PostgreSQL backend/model-key
checks, four native suites and 14 preparation/distribution fixtures. Coverage
includes named assignment discovery, cross-script license denial, revocation,
owner replacement, per-game/transport settings migration, stale/invalid catalog
responses, real two-game cache reuse and per-game replacement cleanup. Full
release verification, host installation, live game registration and gameplay
acceptance remain separate.
