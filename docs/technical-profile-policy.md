# Technical profile disclosure — apollo-profile/1

The technical compatibility profile is disclosed and accepted with an unchecked
checkbox during account creation, before native device registration. A download
alone is not consent. Acceptance time/policy version are stored on the account.
Owner-created test accounts can accept through the support portal. No elevation
is requested for collection; unavailable values are `unknown` (RAM may be null).

## Exact allowlist

| Field | Source / handling |
| --- | --- |
| Windows version/build, architecture | Win32_OperatingSystem selected properties |
| CPU, installed RAM | Win32_Processor.Name; Win32_ComputerSystem.TotalPhysicalMemory |
| GPU and driver | Win32_VideoController.Name and DriverVersion; bounded combined string |
| CUDA/runtime/dependencies | Named installed-package metadata only: Python, numpy, opencv-python, onnxruntime, onnxruntime-gpu, torch, ultralytics, nvidia-cuda-runtime-cu12, nvidia-cudnn-cu12, cupy-cuda12x; Qt version. No CUDA context is created |
| Apollo/script/model identifiers | App version; Auto Swing reviewed source SHA-256; selected small JSON model-manifest filename and SHA-256 (not weights); unknown when unavailable |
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

Customer portal or native Account/Support can revoke sharing and delete reports.
Both operations revoke future uploads and remove current attachments transactionally,
including reports referenced by tickets (ticket attachment becomes null). Existing
registered devices and valid script access are not disabled by revocation. New
device registration requires accepting the disclosed profile again. The customer
can explicitly re-enable sharing through the portal; next native sign-in picks
up that state.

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
No automatic updater is implemented; no promise of silent updates is made here.
