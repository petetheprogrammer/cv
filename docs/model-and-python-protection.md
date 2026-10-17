# Encrypted models and compiled customer Python

## Embedded customer modules (October 17, 2026; not published)

Customer builds now link the 23 Apollo-owned Cython modules into
`python-runtime/apollo_python.exe`. The executable registers its compiled modules
with CPython before startup and imports them from memory; it never extracts source
or `.pyd` files. Third-party CPython/Qt/OpenCV/ONNX/CUDA libraries and notices remain
separate, including third-party `.pyd` files. The main app and paid engines remain
C++; capture/vision and compiler helpers retain their existing separate processes.

Development sources and ordinary Python launching remain supported. Packaging
prepares the portable runtime, compiles/links the embedded executable, and removes
only the allowlisted Apollo sources, older Apollo extensions and bytecode from an
isolated customer stage. Schema 2 of `compiled-python.json` records logical module
paths, module/source hashes, launcher/build-input hashes and the executable hash.
The index contains no Python implementation. Release gates reject loose Apollo
modules, generated source/object files, stale build inputs and redirected paths.

Logical `.py` identities and old `.pyd` paths resolve through that index, even
when empty directories are absent after installation. The executable uses its
own compiled allowlist, not the external index, for imports and entry selection.
It pins Python's search paths to the adjacent portable runtime and prioritizes
its built-in modules over writable-folder lookalikes. Titan compile-review hashes
include the containing executable, so an embedded compiler change invalidates an
old review. The profile collector uses the same embedded runtime.

Source edits still happen in separate modules. A customer module change requires
recompiling/linking this worker and shipping it through the normal signed update;
individual embedded modules cannot be replaced independently. The interpreter's
ordinary isolated CLI remains available for offline test tooling, without granting
licenses or controller authority. Embedding is packaging, not encryption or a
new authorization boundary; binaries remain reverse-engineerable. No backend,
model-key, entitlement, native-engine descriptor or hardware-output policy changes.

Validation includes the real portable executable importing all 23 modules,
diagnostic reloads, AES-GCM vector, native compiler identity, worker EOF/profile
entry, invalid-entry rejection, import-shadowing and commercial adapter boundary.
Unit fixtures cover source/hash/allowlist tampering, development-bundle refusal,
dependency preservation and old-path lookup with absent logical directories.
Resource-card availability and vision selection/start checks use the same logical
module resolver; UI fixtures cover those paths without loose script files.
Clean local verification of source `2e03c8d1e13f8c9ae205d5c0f6b94360f4e96e9d`
passed all 22 stages: 2,022 Python tests (five optional skips), 89 CTests and 280
backend tests without skips. It also passed portable embedded-runtime checks,
fresh encrypted-model defaults, real isolated updater/restart, native licensing
contracts and customer bundle smoke/packaging. Evidence is retained at
`C:\ApolloCI\runner\_local\261017170857-d56c1b\status.json` and `progress.html`.
The embedded executable is 4,559,360 bytes. The tested customer ZIP is
2,135,317,670 bytes, SHA-256
`515b9ee39b92248ec1d505f6de0f2a06bd989767aa20bf4474a5b599e642003b`.
An earlier run was explicitly superseded before build/tests when review found
remaining UI file-existence checks; it is not counted as passing evidence.
No push, GitHub Actions, customer installation or publication occurred. Physical
console/GPU gameplay and a real customer upgrade are separate acceptance checks.

## Customer MLB bundle (October 15, 2026)

The customer model recipe is `distribution/customer-models.json`; it pins the
encrypted Retro v4 container and its public inference manifest. The weights and
key vault are not repository inputs. The public manifest deliberately omits owner
training paths and receipts. It therefore has a new hash and separately wrapped
model registration. The customer calibration retains every original measurement
and default, changing only the detector-manifest hash. Existing owner manifests
and calibrations continue to work unchanged.

Fresh profiles automatically equip `models/mlb-retro-v4.json` only when it exactly
matches the embedded public manifest and its `.ennx` sibling exists. Valid saved
model selections are preserved. Missing old installation paths can recover to
the newly installed model. Automatic selection never falls back to plaintext and
does not start vision, arm output, create a license or bypass server key checks.
Titan uses the shared Xbox/PlayStation calibration; Remote Play keeps its separate
timing adjustment. The measurements retain their original PlayStation provenance;
physical Xbox gameplay is still an acceptance test.

Run the complete local suite with `-CustomerModels <prepared-folder>` (see
`local-ci.md`). The staging tool copies only pinned public metadata and ciphertext,
never owner vaults, checkpoints or other source-folder files. Hash/header failures
stop before modifying the bundle. The final archive includes these exact inputs;
do not append models to an already verified archive or installer.

The new customer key registration must be imported through the authenticated
private owner model registry before real licensed loading works. Local tests do
not prove that registration or public-download availability. Live registration,
fresh-client key issuance, installer/upgrade acceptance and hosting restoration
are pending at this change's initial commit.

Registration follow-up, October 15 at 4:21 PM EDT: the authenticated private owner
registry accepted the one customer Auto Swing registration and displayed its
expected key ID and ciphertext hash as Available. No license/entitlement was
created or redeemed. The compiled model loader decrypted in memory to the exact
original bytes; CPU inference was identical, absent-key loading was denied, and
modified ciphertext failed authentication. A fresh Xbox profile in the real
staged bundle equipped the model/calibration without enabling output.

Packaging follow-up, October 15: all 22 local stages passed against `2086a03`, with
2,015 Python passes (5 optional skips), 87 CTests and 262 backend passes. Exact
tested-file comparisons passed for the Beta 0.4.5 package including the encrypted
model. Its Setup is 2,146,153,436 bytes; the full package is 2,138,468,316 bytes,
both within the existing 2 GiB limits. The existing pinned key signed sequence 6;
the publication tool verified signature, identities and artifact hashes before
and after staging. No upload or publication occurred. The host restored 0.4.4;
PROX independently verified its public manifest signature and installer HEAD.
Live customer key issuance, clean-PC installation, an actual customer upgrade,
physical Xbox gameplay and publication of 0.4.5 remain pending. The installed host
agent's GitHub evidence requirement is unchanged; a local test pass is not a
replacement approval or a fabricated Actions run.

The owner subsequently approved a one-time host publication of this exact 0.4.5
Beta using the completed local results, without GitHub CI. The exact tested commit
is saved on `releases/local-beta-0.4.5-2086a03`, not merged into main. Private draft
release `414257280` contains the 58,960,950-byte transfer and explicit approval.
PROX downloaded the entire transfer back and verified its hash; the local
PowerShell reconstruction produced the exact signed package/Setup and rejected
an incorrect base before writes. The separate host handoff requires a guarded
publication-only switch, preserving the API/database/licenses/keys, unchanged
origin binaries and normal future agent gates. No CI run or host publication was
performed by that upload; the public feed still needs the host transaction.

Host completion was subsequently received at 21:04 UTC on October 15: version
0.4.5 / sequence 6 is live, the prior publication is retained, and a normal
scheduled agent poll reports published with no pending operation or report error.
The host reports only the Beta service restarted and all unrelated infrastructure
and licensing state preserved. PROX independently matched the public manifest
bytes and verified its signature with the existing pin, both artifact HEAD sizes,
and the first/middle/last 64 KiB of both files over normally validated HTTPS.
These are range checks, not full remote artifact downloads. The public Setup now
contains the encrypted MLB model; fresh customer installation, real upgrade,
licensed model loading and physical Xbox gameplay remain client acceptance work.

Local implementation, October 11, 2026. This does not enable production model
delivery or replace the customer release approval process. The licensing backend
and model registry must be updated before customers select encrypted models.

## Distribution contract

Apollo ENNX v1 is an Apollo-specific authenticated container, not a renamed ONNX
file or a claim of compatibility with another product's `.ennx`. Each copy has a
random 256-bit AES key and 96-bit nonce. AES-GCM authenticates the header and
payload. The header identifies the format, random key ID, script product, payload
kind, original SHA-256 and byte count. Parsers reject unknown/duplicate fields,
unsupported versions, invalid sizes, checksum mismatches and failed tags.

Customer manifests retain their exact JSON bytes. When `model` names `ball.onnx`,
the distribution contains `ball.ennx` beside it, with no plaintext ONNX. Apollo
prefers that encrypted sibling and fails closed if it cannot open it, even if an
ONNX file also exists. Original manifest hashes and matching MLB calibration
remain valid. Explicit `.ennx` model references are also supported. Original
owner files and checkpoints remain available for editing and retraining.

The owner tool recognizes ball/baseball/pitch-marker models as Auto Swing,
single-class meter models as Auto Green, and the known aim class sets as Aim
Engine. It refuses conflicting assignments. Fishing, unknown exports, standalone
ONNX files without a supported manifest, and `.pt` training checkpoints become
private archives, with no customer key registration. Checkpoints use `.pt.ennx`
to avoid colliding with an ONNX model of the same stem. Checkpoints are never
unpickled by packaging or verification.

## License enforcement and key storage

`POST /api/models/key` requires the normal authenticated account, current policy
acceptance and one-use signed device proof for the `model-key` purpose. Access
requires all of:

- Registered, unrevoked model with the requested ciphertext and manifest hashes.
- Active matching product, matching account/device public key, current PC
  assignment generation and completed transfer cooldown.
- Unexpired, unrevoked run lease for that same account, PC and product, with an
  unretired package and a currently active matching entitlement.

Key retrieval creates no entitlement, assignment, lease or redemption. Auto Swing
cannot release an Aim Engine or Auto Green model key. Key replies use HTTPS and
`Cache-Control: no-store`. The client additionally checks the selected script,
selected manifest hash, response identity and expiry, and ignores stale replies
after sign-out, script changes or worker restarts.

Qt sends only the individual model key through the vision worker's private pipes.
Access/refresh tokens and signed run leases never enter Python. Model keys never
enter command arguments, environment variables, saved settings or application
logs. The worker waits with a bounded timeout and responds to Stop while waiting.
Windows CNG authenticates/decrypts directly into memory; ONNX Runtime receives
bytes. Apollo does not write a decrypted temporary ONNX file.

This protects stored/distributed files and raises the cost of copying code. It
cannot prevent an authorized user from extracting a loaded model/key from their
own PC's memory. Revoking a model blocks future key requests, not data already
decrypted; output remains governed by the existing script lease/revocation path.

Owner keys are retained in a Windows current-user DPAPI vault outside the model
distribution. Do not distribute this vault. Preserve the original models and a
protected backup; DPAPI is tied to the Windows account and machine and is not a
portable off-site key backup by itself.

The server stores each model key under ASP.NET Data Protection with a separate
purpose and key ID. Back up the existing protected key ring/certificate together
with the database. No shared model key is embedded in the desktop or repository.

## Owner build and preparation

Use a separate Windows CPython **3.12 x64** build environment. Install the pinned
Windows wheels in `tools/requirements-protected-build.txt` with
`pip install --require-hashes --only-binary=:all: -r tools/requirements-protected-build.txt`.
The build interpreter needs Python's headers and `python312.dll`; the local
compiler is MinGW GCC 13.1.0. PROX permits up to eight compilation jobs; hosted
builds remain at two.

```powershell
python tools/build-protected-python.py --output <new-private-build-folder> --compiler <gcc.exe> --jobs 2
# First CMake-install to a fresh isolated customer directory and prepare its
# portable runtime with Prepare-CustomerRuntime.ps1, then:
python tools/install-protected-python.py --bundle <customer-stage> --compiled <new-private-build-folder>
powershell -NoProfile -File tools/Assert-ProtectedPythonDistribution.ps1 -BundleRoot <customer-stage>
python -I tests/integration/protected_python.py --bundle <customer-stage>
```

The 23 Apollo-owned runtime modules include seven script adapters, the worker,
shared vision package, Titan compiler/import helpers, and software profile helper.
They ship as built-in Cython modules in `python-runtime/apollo_python.exe` with
source and executable hashes in `compiled-python.json`. The native application
and paid engines remain C++.
The PowerShell profile collector remains PowerShell; third-party Python packages
and their notices are not transformed. Cython compilation is not encryption.

`_private-build` contains generated C, object files and copied source: never ship it. Owner-only
offline calibration/profiling helpers are excluded from customer bundles.
The final packaging gate rejects readable Apollo Python, generated C, unexpected
extensions, stale source revisions, DPAPI vaults, plaintext models and filesystem
links. The ordinary CMake build/install still supports source-based development;
finalizing the compiled staging bundle is mandatory before `package-verified.ps1`.
`tools/build.ps1 -Stage Bundle` now runs this finalizer and the source-free checks
automatically. CI preparation installs the isolated hash-pinned build environment;
the workflow changes are local and have not been submitted to GitHub.

```powershell
python tools/protect-models.py prepare --source <owner-models> --output <new-encrypted-copy-folder> --vault <private-owner-folder/models.dpapi>
```

Preparation refuses existing outputs, links and manifest paths outside the model
root. It verifies source hashes, generated ciphertext, decryption and the saved
vault. `encrypted-models.json` contains identities/hashes, never decryption keys.
Only selected paid model folders belong in a customer distribution; private
archives stay with the owner.

## Backend activation (pending approval/deployment)

The October 11 unsigned-beta updater change does not activate these endpoints.
No Azure subscription or Windows code-signing certificate is required for model
licensing. The live activation order is:

1. Review the local backend/client changes, authorize CI, then merge and verify
   the exact main commit. Desktop publishing and backend deployment are separate.
2. Approve one schema-maintenance operation: back up database and protected key
   material, restore/rehearse in isolation, and apply only the additive model
   migration. It creates `ProtectedModels`, its product foreign key and unique
   index, plus the EF history entry. It does not alter account/license rows.
   The existing host-agent new-table gate still applies as described below.
3. Deploy that tested backend through Host operations and verify health, existing
   sign-in/licensing and continued public denial of owner routes. The public
   model-import-key endpoint must return the expected server RSA public key.
4. Export RSA-wrapped registrations from the owner's DPAPI vault and import via
   the private owner dashboard. That owner import is not yet a host-agent
   operation; the dashboard remains private. Register only intended paid ONNX
   models, never private checkpoint/archive keys. Confirm native package releases
   are registered for each script before requesting its run lease.
5. Stage selected `.ennx` files with their unchanged manifests in a clean customer
   bundle and test real server key issuance/decryption for each intended script.
   Check wrong-script denial, no-license/expired/revoked access, cancellation and
   sign-out; confirm no plaintext model or key vault ships. Gameplay acceptance
   remains a separate deliberate user test. Only then select/distribute those
   encrypted models; existing owner originals remain preserved.

Local preparation currently contains 15 paid model containers (nine Auto Swing,
four Aim Engine, two Auto Green) and 49 owner-only archives. Registering model
keys does not create a subscription or redeem a customer key. Existing valid
customers use their matching script license and a fresh run lease.

Deploy the reviewed backend with additive migration
`20261011202729_ProtectedModelKeys` using the existing backup, isolated restore,
schema and tested-artifact controls. Do not drop or recreate existing tables.
The live host has not been changed by this implementation.

The installed v2 agent permits nullable columns/non-unique indexes, but deliberately
rejects new tables and unique indexes with `schema_manual_review`. This migration
therefore needs separately reviewed schema maintenance (or a reviewed extension
of that capability) before an ordinary deployment can succeed. This change does
not weaken that gate or authorize an automatic production migration.

After deployment, save the public HTTPS response from
`https://api.sleetvision.com/account/model-import-key` locally. It contains only
the server RSA public encryption key. Fetch it with normal certificate validation,
from the configured issuer. Never export the server's private certificate.

```powershell
python tools/protect-models.py export-registration --vault <private-owner-folder/models.dpapi> --public-key <verified-public-response.json> --output <new-registration.json>
```

The registration encrypts each model key with RSA-OAEP-SHA256, binding it to the
key ID, product, ciphertext hash and sorted allowed manifest hashes. Import the
result at the existing **private** owner dashboard `/owner/models`. Owner
authentication, configured MFA and anti-forgery checks apply. Batch registration
is transactional and idempotent; mismatches or revoked records fail. Registry
pages never reveal the model keys. The existing owner route firewall/allowlist is
unchanged. A model revoke is audited and blocks future loads.

Then test a fresh signed-in client with each intended model/product and run lease.
Do not select encrypted copies in the everyday profile before deployment and
registration. The currently working plaintext selections remain available during
this local staging step. No new license key redemption is needed.

## Local evidence and limits

- 60 focused backend tests passed, including model registration, separate script
  access, replay rejection, revocation/expiry and existing public-hosting/session
  regressions. The new migration ran in disposable PostgreSQL databases.
- Seven C++ suites passed, including model-key IPC success/denial/malformed input,
  late-reply cancellation, `.pyd` path handling, Titan startup and desktop smoke.
- Nine encryption/IPC/registration-export Python tests passed in the owner build
  environment; 47 worker and 42 aim/meter/paid-adapter tests passed in Apollo's
  actual Python runtime. Five additional backend maintenance/migration tests
  passed, including preserving the agent's separate-review gate for new tables.
- All 23 compiled modules imported without Apollo source files; compiled worker
  startup/EOF, profile entry point, script reload, CNG vector and Titan compilation
  passed without controller output.
- The owner's 32 ONNX and 32 checkpoint copies decrypted to exactly the preserved
  original hashes. Compiled decryption and in-memory ONNX inference matched the
  original Retro v4 model on identical CPU inputs; original manifest bytes matched.
- The compiled MLB adapter also loaded the encrypted Retro v4 model with CUDA and
  processed a generated blank frame without controller output.
- Production key issuance, customer downloads and physical gameplay with encrypted
  models are not claimed. No push, GitHub CI or backend deployment was performed.
