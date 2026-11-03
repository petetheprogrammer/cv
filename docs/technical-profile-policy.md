# Technical profile disclosure — apollo-profile/2

The October 16 customer-activity implementation adds signed-in aggregate Auto
Swing trigger counts and last-reported Apollo version per registered device.
These are numeric command totals, not controller streams or confirmed gameplay
outcomes. See [customer activity](customer-activity.md) for exact semantics,
retry behavior, retention, withdrawal and rollout. The account disclosure and
Discord notice include these fields. Existing license and sign-in policy gates
remain unchanged; upload success is never required to keep a valid lease.

The October 11 local desktop change prepares a technical compatibility profile
automatically on the first ordinary launch, before sign-in. The download notice
in `discord-download-disclosure.txt` must accompany that build's Discord download
link. It describes the local scan and later account linking; posting the notice
is a distribution step, not something the desktop can verify. Downloading a file
does not run the collector.

The local scan runs without elevation in a separate process, with a 20-second
deadline. Apollo opens its protected device key asynchronously and respects a
previously saved local withdrawal before starting the scan. The sanitized profile
stays in process memory; no profile payload is saved to disk or uploaded before
verified sign-in. Closing Apollo or cancelling/signing out discards it. A later
launch can recollect it. An unchanged signed-in profile retains existing upload
throttling; first-launch collection is not an anonymous backend endpoint.

Account-linked uploading is still accepted with an unchecked checkbox during
account creation, before native device registration. A compact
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

### October 11 local verification

The Release desktop build and `profile_collection`, `licensing` and
`account_dialog` suites passed locally. The staged real collector produced an
unlinked in-memory profile with a synthetic test identity, no account request
and no diagnostic payload written to disk or printed. Cancellation discarded
it. The disconnected desktop smoke also passed. The tested executable was
installed in the isolated preview after normal shutdown, preserving its settings
and the normal owner executable. No fresh production account upload, Discord
publication, GitHub CI, push or host deployment is claimed for this change.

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

### Remembered native sign-in (seven-day backend deployed November 1, 2026)

The primary host now runs the exact tested backend from
`8508e8a0c53aaf2808fdc16802003ea0bf8eebe1`. PROX deployed it through the existing
pinned private SSH connection at November 1, 2026, 7:19 PM EST, using retained
local release run `261026232429-5e9cc3` (288 backend tests passed). The approved
archive SHA-256 is
`7eeb4da3ac79d3aba4fc0acf2b50637e49c4a81f2f25e136dafe5676971f9b4f`.
A protected backup restored successfully with all 32 table snapshots matching
before the service switch. There was no schema or signing-key change, and no
license/account operation. The database, tunnel, update services and Plex were
preserved. Host operational evidence stays in
`D:\ApolloLocalReleases\seven-day-8508e8a-20261101`; no private backups belong in Git.
Post-deployment checks matched all 396 installed package files and private
liveness/readiness. Host and independent PROX public HTTPS checks confirmed
account-login availability and denial of public owner/health routes. The backend
agent is enabled, healthy and has no pending operation or recovery journal.

Apollo 0.4.10 already requests the new duration. A fresh interactive sign-in is
required once after this rollout; an existing one-day token cannot be extended.
The Account window must show the actual remembered expiry before considering a
user's restart acceptance complete. This deployment does not claim an observed
customer login, PC reboot or elapsed seven-day live session.

### Script-start Account prompts (November 2)

Start Vision/menu requests can require an asynchronous product authorization even
when the account is already signed in. A pending or expired menu lease must not
be treated as missing authentication: keep Account closed during those checks.
Only a signed-out request with no login/restore already in progress automatically
shows Account. The menu-bar Account action remains available in every state.
Background restoration does not raise or flash a hidden Account window. These
presentation changes grant no menu/run access and preserve each script's signed
authorization and inline failure reporting. All five focused desktop suites passed
(`account_dialog`, `remembered_sign_in`, `licensing`, `swing_controls`, `cv_window`).
The exact tested EXE was installed locally with a preserved backup, and installed
smoke checks passed. A real signed-in menu request completed with Account hidden.
The same UI fix is included in published Beta 0.4.12; customer upgrade acceptance
remains separate from the successful local runtime check.

### IPv6 reboot correction (deployed November 2)

Read-only investigation found matching PC fingerprints before/after restart and
a valid, decryptable seven-day cache, but different server-observed IPv6 addresses
within the same /64 network. Exact-address binding rejected these sessions.
New interactive sign-ins now record a signed network-binding version: IPv6 uses
the observed /64 prefix, while IPv4 (including mapped IPv4) stays exact. Loopback,
link-local and multicast IPv6 remain exact. Client headers cannot select the peer
or relax the policy. A different prefix/family still requires interactive login.
The protected device key, profile, original deadline, token rotation, device
revocation and separate script authorizations remain required.

Previously issued tokens without the new claim retain exact-address binding;
refresh cannot upgrade them or extend their expiry. One fresh sign-in is needed
after backend rollout to adopt the new policy. No desktop update or database
migration is needed. All 11 focused policy tests passed locally, covering IPv6
rotation, changed prefix/family, IPv4/mapped IPv4, old signed bindings, unknown
binding versions and fixed expiry. Full local release run `261103000348-21a493` passed 293
backend tests, 95 CTests and 2068 Python tests
(5 optional skips). The exact tested backend at `b18cc32389ecfa73156d3ccc5e97ff2c90d7ae97`
was deployed at `2026-11-03T00:17:16.6767687+00:00` after protected backup and isolated restore
rehearsal. Running file inventory, private health and independent PROX public route
checks passed. No migration, license/account/key change or desktop publication.
The prior backend is retained for rollback; adjacent services and desktop feed
were preserved. One fresh interactive sign-in and a real PC reboot still need
user acceptance. No GitHub Actions run. Operational receipts are local to
`%LOCALAPPDATA%/ApolloProject/SignInInvestigation/Deploy`; protected backups stay
on the host.

After a fresh browser sign-in, compatible desktop/server builds can remember
authentication for a fixed seven days from that original sign-in. Reopening checks
the same protected device public key, the public network observed by the server through
the existing trusted ingress, and a digest of Windows version/build/architecture,
CPU, RAM, GPU and GPU driver. The PC-details digest is client-reported matching
information, not hardware attestation. It does not replace the protected device
key or change device-transfer rules. Script, model, capture, calibration and
connection choices do not change the fingerprint.

The desktop stores only a rotating refresh credential and bounded session metadata
in `sign-in.dpapi` under the selected settings directory. Current-user Windows
DPAPI encryption binds it to the configured issuer and device key, with atomic
replacement and no plaintext fallback. It does not persist passwords, access
tokens, script entitlements or execution/menu leases. This encrypted credential
is separate from the memory-only unlinked technical profile. Explicit **Sign out**
forgets it; ordinary app closure retains it until its original deadline.

Restoration refreshes the credential, proves possession of the registered device
key through `/api/devices/resume`, and reads current account status. It cannot
register/assign a PC, transfer access, redeem a key, accept a policy or start a
script. Auto Swing, Aim Engine and Auto Green still require their separate live
entitlement, product/package checks and new signed menu/run authorizations.
Revocation and the five-minute recent-login requirement for sensitive operations
remain in force. Refresh never advances `auth_time` or the original deadline.

An expired session, changed network/PC details, revoked device, security-stamp change
or invalid credential requires a fresh interactive sign-in. A temporary network
failure retains the protected credential within its original window and offers
a retry from Account; it does not grant offline account access. Unknown required
PC details disable remembered sign-in. Driver/Windows updates or VPN/network
changes may therefore require sign-in earlier than once/week. Clock rollback
checks and a monotonic in-process deadline prevent extending the local window.

The seven-day update requires both desktop and backend rollout; no database
migration or new signing authority is needed. Updated desktops request
`apollo_session_days=7` during token exchange. A fresh authorization-code exchange
on an updated server binds signed session mode `2` (604800 seconds); old clients
without that capability retain mode `1` (86400 seconds). Session description
format version `1` and the DPAPI cache format remain compatible. Existing mode-1
tokens and saved one-day caches keep their original expiry. A refresh cannot
upgrade them, regardless of requested days; the longer duration starts at the
next fresh interactive login. New desktops still accept the shorter window from
older servers. The Account screen shows the actual server-issued expiry.

Unsupported requested durations are rejected when binding a new remembered
session. The desktop rejects any saved/server-described window longer than
seven days. Product leases, menu authorizations, entitlement expiry, token
rotation, replay rejection, web/owner cookies, transfer cooldown and daily profile
collection limits are unchanged. The seven-day backend rollout is complete;
live restart/sign-in acceptance remains outstanding. The deployment reused the
previously tested package and did not change the desktop update feed.

Focused verification at commit `c76a4a2`: all 57 `NativeSession`,
`AccountSecurityTests` and `SecurityTests` cases passed on Windows with a fresh
disposable PostgreSQL cluster. This covers day-three/day-six resume, the exact
seven-day boundary, original one-day deadlines, changed IP/device/profile,
refresh rotation/replay rejection, product separation, revocation and a script
license expiring before its remembered login. Evidence is retained locally at
`artifacts/verification/seven-day-signin/backend.trx`; no production database was
used. Desktop run `261026175450-05bcc7` at `609a8c6` subsequently passed its build
and all 19 selected CTests, including `remembered_sign_in`. The local difficulty
preview contained these client changes while the backend still issued one-day
sessions. That October 26 focused run was not full release verification. The
later complete release run and November 1 deployment are recorded above.

After native sign-in/device registration and the existing sharing checks, Apollo
links the in-memory startup snapshot to that server-registered device and uploads
it through the existing signed endpoint. The observed IP is added by the server
at connection time, never guessed by the local collector. A snapshot older than
one day is discarded and recollected. A scan still running when browser sign-in
begins can finish and link afterward; a cancelled or withdrawn scan cannot revive
after a subsequent sign-in. The local result is consumed once, so it cannot be
reassigned to a second account. No account token, private key or device/account ID
is included in the unlinked diagnostic snapshot.

Each startup checks for changes; unchanged routine uploads are throttled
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
