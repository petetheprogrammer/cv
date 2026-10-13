# Local security review before tester onboarding

Reviewed October 13, 2026 on `feat/shared-titan-calibration`, starting from
`7a7abf2`. These fixes are local source changes, not a deployment, customer
installation or claim that the existing public download contains them.

## Findings and changes

| Finding | Exposure and practical limit | Resolution |
| --- | --- | --- |
| Model manifests could reference UNC, device or outside-directory paths | Opening an attacker-supplied manifest could initiate an unintended Windows network-file lookup, potentially including SMB authentication. This requires a malicious model manifest to reach the local loader; it is not a demonstrated account takeover. | Validate relative paths before filesystem lookup. Reject absolute/drive/UNC/device paths, traversal, alternate streams, reserved names and symlink/reparse components, including the `.ennx` alternative. |
| Plain-model validation and inference read different bytes | The loader checked the ONNX hash and then returned its filename. Replacement between validation and inference bypassed that content check. External tensor sidecars were also outside the manifest's hash. A process already controlling the same Windows user remains outside the app's security boundary. | Read a bounded snapshot, verify its hash and pass those exact bytes to ONNX Runtime. External sidecars fail; supported models must be self-contained. Bound encrypted-model and manifest reads on the stream too. |
| Pinned Qt 6.10.3 affected by published advisories | QtNetwork has a malformed HTTP response denial-of-service issue. HTTPS/pinned service configuration limits who can supply those responses. Additional XML advisories affect the dependency; a direct XML exploit path in Apollo was not established. | Upgrade to Qt 6.11.3, require it in CMake and update build/package/test paths and cache identities. Keep MinGW 13.1. The narrow aqt 3.3.0 adapter selects Qt's split MinGW repository without disabling metadata or archive checksums. |
| Pinned ONNX 1.19.1 affected by published advisories | Published issues include external-data handling and model conversion. ONNX authoring/validation is distinct from ONNX Runtime inference; not every advisory is reachable in the customer worker. | Pin ONNX 1.23.2 for the runtime lock and test environment, using official Windows-wheel SHA-256 values for supported Python versions. |
| Security documentation described an obsolete app | It incorrectly said the app had no account system, diagnostics or updater, and no TCP/UDP endpoints. | Update `SECURITY.md` to describe present customer boundaries and identify the older transport-specific notes. |

Primary dependency advisories:

- [QtNetwork CVE-2026-76151](https://www.qt.io/blog/security-advisory-cve-2026-76151).
  The vendor identifies a read-only over-read/DoS, not code execution; fixed
  Qt 6.11.2 and later includes the correction.
- [Qt XML CVE-2026-78253](https://www.qt.io/blog/security-advisory-cve-2026-78253).
- [ONNX published advisories](https://github.com/onnx/onnx/security/advisories),
  including [external-data attribute injection](https://github.com/onnx/onnx/security/advisories/GHSA-538c-55jv-c5g9)
  and [version-converter bounds checking](https://github.com/onnx/onnx/security/advisories/GHSA-hwpq-hmq9-wj77).

## Review scope

Inspected account authentication/recovery, browser handoff, remembered sessions,
device proof/challenge handling, separate product leases and model-key release,
private owner-route boundaries, package/update verification and installation,
download serving, encrypted models and selected Remote Play parsing/credential
storage. Looked for obvious private-key/access-token literals in tracked
non-fixture source without printing potential secret values; none matched that
limited scan. This is not a repository-history secret scan or an external pentest.

No verified licensing bypass was found in that review. This is a scoped result,
not proof that all vulnerabilities have been eliminated. No production account,
key, database, host service, update queue or physical controller was modified.

## Local validation

- Fresh Release build of the app and all native test targets with Qt 6.11.3,
  development bypass off and internal customer tools off; compilation at most
  eight jobs, tests at most two.
- All 61 CTests passed across the main run and the targeted native-window rerun.
  The initial offscreen desktop smoke check could not restore a 1400x850 window
  on the virtual screen; smoke/layout restart passed using the Windows platform.
  This includes licensing, signed packages/updates, Remote Play parsers,
  credential storage, controller contracts and customer UI boundaries.
- 118 backend security/licensing/model-key/public-routing/update-host tests
  passed against a disposable local PostgreSQL instance, with no skips.
- Actual Qt 6.11.3 browser PKCE exchange and CNG device registration passed
  against another disposable backend instance (one additional test).
- 58 focused Python checks passed, including encrypted-model authentication,
  Windows DPAPI, key IPC, blocked model paths, bounded reads, real CPU inference
  from verified bytes, external-sidecar refusal, export shapes and detectors.
- All 23 customer Python modules compiled with the pinned Cython toolchain.
  All 17 model-security/inference checks also passed against the compiled
  `model_crypto.pyd`; its source receipt matched the reviewed files.
- Ten local CI routing/cache tests passed; the new installer adapter participates
  in dependency and compiler-cache identities.
- A real CUDA convolution passed with ONNX 1.23.2 and ONNX Runtime GPU 1.23.2.
  This did not capture gameplay, open a console or send controller output.
- pip-audit found known advisories against the previous ONNX pin and none against
  the 23 packages in the updated customer runtime lock on the review date.
  Locked NuGet restore/audit found no reported direct or transitive vulnerabilities
  for the backend and update-host projects. These tools do not audit every
  native DLL, driver, the embedded CPython interpreter or the operating system.

The first Python export-suite invocation lacked the optional Ultralytics training
package; its unrelated model-catalog test did not run. Both export-validation
tests relevant to the ONNX change passed. Missing optional crypto tooling was
installed into an isolated review environment and the encrypted-model tests
subsequently passed without skips. No existing owner Python environment was
upgraded in place.

Generated evidence is kept locally under `artifacts/security-review` and related
`artifacts/security-*.log` files. It is not committed or uploaded.

## Before the two testers receive this build

1. Run the authorized PR verification and publish a new tested customer package;
   committing these fixes does not update an existing installer or release.
2. Exercise the exact package on a clean tester PC: install/update/restart,
   account verification/sign-in, matching script license and model loading.
   Confirm a wrong-script license cannot enable it, and revoked/expired access
   stops output. Existing synthetic checks do not replace that acceptance test.
3. Verify the actual chosen connection and gameplay timing. Xbox gameplay remains
   unverified without an Xbox; Remote Play timing must remain separate from Titan.

Separate existing release work includes model/package registration and delivery,
recovery of signing keys, and off-site recovery. This review did not prove those
operations complete or assess the live host's patching/firewall/credential state.
Do not share owner-only tooling, configuration or keys with testers.

## Authorized release follow-up

On October 13 the owner requested the full CI, merge and publication sequence.
Version 0.4.5 includes these fixes and the staged Titan/control-panel changes.
The local Windows runner was online; the previous 0.4.4 host publication reported
complete with no pending operation. Automation must stop on failed checks,
changed source or main, unexpected release metadata, an uncertain write, or a
host publication failure. Publication is complete only after the host report
and independently verified public manifest agree. This authorization does not
turn a development-PC check into clean-PC or physical gameplay evidence.
