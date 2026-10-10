# Separate script licenses

Local implementation, October 10, 2026. The owner subsequently authorized
push/CI and immediate backend deployment after approved checks. Deployment and
release registration require their own evidence; this document does not claim
they completed. The owner chose separate licenses for each script. Customer
sale readiness still depends on the acceptance work below.

| Owner key product | Product identity | Required signed package |
| --- | --- | --- |
| Auto Swing | `auto-swing` | `packages/auto-swing.apkg` |
| Aim Engine | `aim-engine` | `packages/aim-engine.apkg` |
| Auto Green | `auto-green` | `packages/auto-green.apkg` |

The existing owner key form selects a product. Redemption adds access only for
that product; an Auto Swing key cannot unlock Aim Engine or Auto Green. Existing
accounts, redemption records, grants, keys, PC assignments and expiry dates keep
their meaning. Backend initialization inserts missing product catalog entries;
no schema migration or entitlement backfill is required. Previously revoked
access stays revoked. Owner pages remain private under the existing ingress and
MFA restrictions.

## Customer runtime

All three products require a nonce-bound menu capability, a signed package for
the selected product, and a server run lease bound to that exact package hash,
registered PC and protected device key. Menu permission cannot authorize output.
Switching products clears the previous menu/run state and package selection.
Responses from requests for an earlier product cannot unlock the new selection.
Only one paid vision engine is active at a time; controller output still needs
deliberate enablement and a fresh matching Titan receiver.

Aim tracking and correction now live in `src/paid/aim.*`; meter motion fitting and
release planning live in `src/paid/green.*`. `ProtectedExecution` validates the
package, lease and local device-key possession, then checks UTC and monotonic
expiry on every frame. A hard renewal denial, logout or expiry stops vision and
cancels pending output. An unavailable server does not extend a lease; a valid
existing lease retains its original deadline. Revocation is noticed on renewal,
not by a permanent push connection. Offline access is bounded by lease expiry.

The customer adapters in `distribution/customer-scripts/` emit raw `APAD/1`
target measurements or `APGD/1` meter measurements. They do not contain tracking,
release scheduling or actuator packet encoders. Shared ONNX/pixel measurement
helpers reside in `python/apollo_cv/aim_detection.py` and `meter_detection.py`.
The owner reference implementations remain in `scripts/cv/`; customer CMake
installation, build synchronization and package allowlists use the measurement
adapters. Renaming an adapter does not add an engine to it.

The native decoder rejects precomputed actuator packets, wrong model hashes or
settings revisions, nonfinite/out-of-bounds coordinates, overflow, duplicate
timestamps and stale frames. Green scheduling independently requires fresh
physical hold information read by native code. Python's hold hint only avoids
unnecessary detection while idle. Target selection, capture/receiver freshness,
hold gating, cancellation and explicit output toggles remain required.

The signed descriptors bind the new products to the compiled paid-engine source
fingerprint. The existing MLB descriptor/fingerprint and registered package are
unchanged. Packages are signed descriptors, not model containers or encryption.
Models remain local ONNX manifests/weights; model confidentiality is not claimed.
This is not protection against a determined attacker patching their own process.

## Prepare and deploy

1. Review the local code and request CI/push when ready. Production deployment
   still follows approved passing-main verification and the existing deployment
   controls, with an immediate or scheduled maintenance time chosen by the owner.
2. Deploy the backend catalog/menu changes using that workflow. Do not use the
   advanced grant form as a release-registration shortcut for an existing user:
   doing so creates extra entitlement days.
3. From the exact tested build, create immutable packages with
   `apollo_sign_package --product aim-engine` and `--product auto-green`, specifying
   the existing publisher key, a new version and new output path. The publisher
   public pin and backend lease-authority public pin remain separate.
4. Register each exact package hash/version as a non-retired Beta release under
   its own product. Preserve the original Auto Swing package/release and all
   existing account data. Registration by itself does not deliver a package.
5. Stage the customer build with `APOLLO_DEVELOPMENT=OFF`, internal tools disabled,
   the current HTTPS issuer/public pins, and all matching packages. Sign in fresh
   and deliberately redeem a key for the chosen new product. Do not reuse a
   previously consumed key or silently restore the owner's revoked grant.
6. For each new product, confirm live menu access, package-bound lease issuance,
   model loading and gameplay through the physical capture/controller/receiver
   path. Deliberately enable output, test revocation while active, sign-out,
   expiry/offline behavior, product switching and reconnects. Validate model
   accuracy, timing and latency on the intended games before marketing claims.

## Local verification and remaining release work

The native algorithms matched the existing Python reference tests across 431
scenarios and 10,219 frame decisions (meter deadline tolerance at most 1 ms).
Focused native tests cover separate products, menu-vs-run separation, copied
device keys, malformed measurements, physical hold requirements, expiry,
clock rollback, wrong-product renewal and package tampering. Regression checks
also cover the existing MLB runtime, controls and controller protocols.

Backend tests use disposable PostgreSQL/HTTPS instances and synthetic accounts;
84 focused tests passed, including key scope/revocation, report search/history,
private owner access and Eastern daylight-saving transitions. Browser checks and
screenshots cover desktop and mobile layouts. The relevant Python detector,
reference and distribution tests passed; three optional meter fixtures were
skipped. These are local checks, not a GitHub CI result or physical acceptance.

A separate Release build with development bypass and internal tools disabled is
staged at `dist/Apollo-Licensed-Products-20261010/`. Its signed Aim/Green packages
use version `native-local-20261010.1`. Package signatures, product identities,
payload hashes, exact compiled descriptors and the customer adapter allowlist
were checked; the final installed staging executable passed a hardware-free
startup/layout check. The normal Apollo installation was not replaced. A
public-only registration/deployment handoff and receipt are retained under
`artifacts/licensed-products/` and the handoff was copied to the PROX Desktop.

Remaining: production deployment and registration, real licensed Aim/Green
gameplay/revocation acceptance, customer installer/release delivery, and the
previously documented model/device validation. No live hosting service was
restarted, no user key was issued or restored, and output was not enabled by the
automation. `customerReleaseReady` stays false.
