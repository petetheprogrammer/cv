# Technical profile disclosure — apollo-profile/2

The technical compatibility profile is disclosed and accepted with an unchecked
checkbox during account creation, before native device registration. A compact
summary remains visible; the full field/retention/withdrawal disclosure expands
on that page and is available at `/account/technical-profile`. A Discord/download
notice can link to it but is not recorded as acceptance. Acceptance time/policy
version are stored on the account. Successful registration signs the user in and
continues the existing local/PKCE return instead of requesting the password twice.
Existing accounts with old or withdrawn acceptance get one explicit browser
acceptance step during native sign-in. GET requests and sign-in alone never
accept a policy. Already-current acceptance does not show another acceptance form.
Owner-created test accounts can also accept through the support portal. No elevation
is requested for collection; unavailable values are `unknown` (RAM may be null).
Current acceptance is required for device activation/transfer and every new
paid-script lease, not just registration. Version 1 acceptance does not authorize
version 2: customers must explicitly read/accept again. Actual upload success is
not a licensing prerequisite; unavailable hardware fields remain unknown.

## Exact allowlist

Sign-in troubleshooting is separate from the uploaded technical profile. Apollo
keeps a random per-attempt support reference and at most eight fixed
stage/HTTP/network result codes in app memory. The server keeps only reference,
stage, HTTP status and timestamp for up to 20 minutes / 128 outcomes in memory;
restart clears them. There are no account IDs, IPs, passwords, codes, tokens,
full URLs, request bodies or exception text in this buffer. Only the private,
authorized owner interface can view it, and owner reads are audited. These
minimal operational outcomes do not initiate hardware collection or re-enable
withdrawn profile sharing, and a reference is not an authentication credential.

| Field | Source / handling |
| --- | --- |
| Windows version/build, architecture | Win32_OperatingSystem selected properties |
| CPU, installed RAM | Win32_Processor.Name; Win32_ComputerSystem.TotalPhysicalMemory |
| GPU and driver | Win32_VideoController.Name and DriverVersion; bounded combined string |
| CUDA/runtime/dependencies | Named installed-package metadata only: Python, numpy, opencv-python, onnxruntime, onnxruntime-gpu, torch, ultralytics, nvidia-cuda-runtime-cu12, nvidia-cudnn-cu12, cupy-cuda12x; Qt version. No CUDA context is created |
| Apollo/script/model identifiers | App version; selected signed commercial package SHA-256 when available; selected small JSON model-manifest filename and SHA-256 (not weights); unknown when unavailable |
| Capture | Selected capture name, matching Win32_PnPSignedDriver version when available, requested width/height/FPS |
| Titan | Existing connection-state snapshot. Firmware remains unknown because the current desktop status API does not expose a verified firmware value; no new USB query is sent |
| Paths | Selected script/model paths only, at most 12 × 1024 characters; Windows username prefix replaced with %USERPROFILE%. No filesystem traversal |
| Diagnostic events | At most 100 structured uppercase error codes, component enum and timestamp; currently WORKER_FAULT from the desktop. No free-form worker stdout/stderr, gameplay data or controller traces |
| Account/device, timestamps and observed IP | Server links authenticated account and registered device to collection/receipt/expiry times and the actual connection IP. No untrusted forwarded-IP header is accepted |

Schema version is 1. API rejects unknown fields, invalid dates/events, oversized
strings and reports over the signed payload bound (64 KiB); Kestrel request cap
is 100 KiB. At most eight accepted reports per account/day, plus general request
limits; deleting reports does not reset that count. Additional server redaction
removes common credential patterns and email addresses from text fields. Redaction
is defense-in-depth, not permission to put secrets into ticket text or paths.
Do not name models/scripts with secrets. No raw diagnostic-log files are uploaded.

Not collected: gameplay recordings, screenshots, model weights, training datasets,
browser data, Wi-Fi credentials, serial numbers, installed application inventory,
clipboard, keystrokes, controller input/output streams, remote-desktop sessions,
or arbitrary files. Ticket subject/message are customer-authored and bounded.

## Licensing identity is separate

The displayed Device ID/HWID is SHA-256 of a persisted P-256 device public key,
not a hardware-spec hash. Windows CNG first uses the Platform Crypto Provider
(TPM where supported), otherwise the Microsoft Software Key Storage Provider
with private-key export disabled and current-user protection. Existing software
keys remain stable when a TPM later becomes available. Losing/reinstalling the
Windows key store may require device transfer. GPU/RAM/driver/IP changes do not.

Server stores public key, key digest, display name, first/last seen, protection
label and last observed IP. The protection label is client-reported. **Hardware
attestation is not verified or claimed.** Possession is verified with single-use
signed challenges. Device key material never enters the diagnostic profile.

## Refresh, consent and deletion

After native sign-in/device registration, collection runs in a separate process.
Each signed-in startup checks for changes; unchanged routine reports are throttled
to once/day, changed routine reports to at least one hour apart. A ticket requests
a fresh report. Failed uploads remain in a bounded in-memory retry slot (five-
minute retry); restart recollects instead of persisting diagnostic content. A
collection timeout stops only the collector. Licensing renewal uses its own timer;
an upload failure does not invalidate a signed lease or interrupt capture.

The customer portal at `/support` can revoke sharing and delete reports; the
public policy page at `/account/technical-profile` links to those controls.
The current local desktop build removes **Privacy & device details**, including
its sharing controls. Device identity, observed-IP recording, collection and
acceptance requirements are unchanged. Browser withdrawal and report deletion
revoke future uploads and remove current attachments transactionally,
including reports referenced by tickets (ticket attachment becomes null). Existing
device identities remain usable for support and reacceptance, but activation,
transfer and lease issuance/renewal are denied until current acceptance is explicit
again. Previously issued leases keep their original deadline (at most 15 minutes);
withdrawal does not extend or immediately erase them. Expiry still cancels paid
execution/output. Temporary network/upload failures are not withdrawal.

The retained native withdrawal implementation stops collection immediately, drops
pending profiles, and stores a local withdrawn flag, including when server deletion
cannot be confirmed. It never silently clears that flag at sign-in. Builds with
the previous privacy dialog can explicitly reaccept using **Review and enable
sharing**; the current local build has no native reacceptance entry point. Browser
policy acceptance alone does not clear a pre-existing local withdrawn flag. The
portal continues to support explicit policy-version acceptance on the server.
Portal-side withdrawal is observed at the next upload/lease response; the server
rejects uploads/new leases immediately under the account lock. No collection
permission or valid lease is inferred from an upload error.

Diagnostic attachments default to 30 days from receipt, configurable to 1–365
days through Security:RetentionDays. An hourly job physically removes expired rows;
ticket/dashboard reads exclude expired reports immediately. Ticket text, account/
licensing records and access/upload/deletion audits are separate records and do
not expire with attachments. Support staff is currently only the database Owner;
each owner ticket read/search is audited. Customers cannot read another account's
ticket or attachment, and cannot access owner search/grant routes.

Backups need their own protected retention and deletion-replay procedure, detailed
in backend-operations.md; deletion from the primary database is not instantaneous
erasure from old backups or storage media. Expanding telemetry requires a new
disclosure/policy version and acceptance. This permission does not authorize
remote desktop access, hidden control, driver installation or other system changes.
The separate signed-manifest updater has an explicit check/download/restart flow;
accepting diagnostics does not authorize silent installations or Titan programming.
