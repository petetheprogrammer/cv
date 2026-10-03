# Commercial execution boundary (review fix)

The dd49e35 filename/source-hash paywall was not a security boundary. An unrestricted
Python runner can run copied/edited Python; signing or encrypting the package
does not undo that fact. We removed that classifier instead of extending it.

## Implemented containment and separation

- Commercial selection is explicit in Account / Support. `ProtectedPackage`
  verifies a publisher signature, signed product/package/version identity and
  payload integrity. Filenames/extensions do not decide whether it is licensed.
- `ProtectedExecution::start` and `switchPackage` reverify the immutable payload
  snapshot and a matching signed, unexpired, device-bound lease. Direct native
  invocation follows this boundary too. Invalid signatures, edited payloads,
  missing/expired leases and wrong products are rejected. Python runtimes are
  rejected even if their manifest is signed.
- The custom Python worker refuses a protected execution kind at both start and
  live switching, independent of optional UI callbacks. Python IPC cannot accept
  product/package fields. No protected bytes are interpreted as Python.
- The native engine ABI/implementation is NOT shipped. Even fully valid packages
  and leases return `commercial_native_engine_unavailable`. No DLL is loaded, no
  capture is opened, and no controller output is generated. Environment/development
  flags do not change this. The current native command-line identity arguments
  are validation inputs only, not proof of local device possession; a future
  enabled engine must derive/verify its device identity internally, not trust them.
- Release build and install scripts use a customer source allowlist: ordinary
  free/custom scripts remain supported, but the editable Auto Swing prototype and
  swing helpers are not included. Its displayed card has an inert placeholder.
  Packaging verifies those exact installed files and rejects stale/extra sources.
  Previous generated bundles are archived locally, not distributed or deleted.
- Owner Debug builds with APOLLO_DEVELOPMENT retain the unchanged prototype for
  research/regression/development. The source repository and historical copies
  remain editable and copyable. They are NOT a licensed commercial distribution.
  A user who already has that implementation can run it elsewhere; this change
  does not claim to prevent that or retroactively revoke it.

`customerReleaseReady` and `commercialEngineAvailable` are false in build/package
manifests. Owner promotion preparation now rejects that state. Passing CI validates
the containment and unrelated regression suites, not a completed paid engine.

## Signed container contract

One file, at most 32 MiB: six-byte `APKG1\0` magic, a four-byte big-endian manifest
length (2–8192), UTF-8 canonical compact Qt JSON manifest, 64-byte P-256/P1363
signature, then payload bytes. The signature covers `apollo-package-v1\n` plus
the exact manifest bytes. The publisher public SPKI is pinned independently with
APOLLO_PACKAGE_SPKI; never trust a key supplied by the package itself.

Exactly these manifest fields are permitted: schema=1, product="auto-swing",
packageId, version, runtime="apollo-native-v1", payloadSha256 and payloadBytes.
Unknown/duplicate/noncanonical fields are rejected. The lease package_sha256 is
SHA-256 of the entire signed container, not just its entry filename or source.
No publishing/signing UI or private package delivery is implemented yet; tests
create disposable signed fixtures with a throwaway protected software key.

## Work required before enabling commercial execution

Port the protected implementation into a reviewed native engine without exposing
an equivalent editable Python implementation in customer artifacts. The engine
must internally verify build-pinned publisher/lease authorities and device proof
before initial/direct invocation and live switching, maintain UTC plus monotonic
expiry without network/USB/key-store work in processing loops, and neutralize all
pending output on expiry. It must not expose an unrestricted unlicensed callable
implementation. Complete the native ABI, package publication, device-possession
integration, authenticated IPC/output boundary, integration/hardware acceptance,
and independent security review before changing either release-readiness flag.

This is an intentional fail-closed milestone, not a finished native Auto Swing
port, a Python sandbox, or a promise that native code is uncrackable.
