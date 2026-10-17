# Apollo native PS5 Remote Play — implementation in progress

The owner selected an original Apollo protocol implementation on October 10,
2026, after initially permitting a chiaki-ng experiment. The active branch is
`feat/apollo-native-remote-play`. The separate `feat/ps5-remote-play` experiment
is parked, uninstalled and unpushed. Do not ship or install that experiment as
the native implementation.

## Working code

- `src/remote/discovery.*`: an original Qt UDP discovery client and bounded
  response parser. It sends one query to an explicitly supplied private IPv4
  address. Responses must come from that address and discovery port and identify
  the supported PS5 protocol. Duplicate fields, malformed ports, invalid UTF-8,
  control characters, oversized replies and unsupported identities fail closed.
- `apollo_remote_probe PRIVATE_PS5_IPV4`: reports discovered metadata, explicitly
  reporting `paired=false` and `controllerOutputAvailable=false`. It does not
  scan, wake the console, authenticate, create credentials or send inputs.
- `src/remote/receiver.*`: independent instances of Apollo's existing original
  Swing, Aim and Green GPC state machines running as C++. USB DualSense mapping,
  physical freshness, neutral-before-reconnect, queue aging, cancellation and
  release latches are tested. The new output bridge connects these to the native
  transport; script gameplay acceptance is still required.
- `http_response.*`, `crypto.*`, `credential_store.*`: bounded incremental HTTP
  framing, Windows CNG random/AES operations and current-user DPAPI storage.
  Registration requires a body length; session setup explicitly opts into the
  protocol's header-only exchange. Duplicate fields, unsupported framing and
  oversized messages are rejected. CFB encryption alone does not provide a MAC.
- `registration.*`, `apollo_remote_pair`: original reference-informed PS5 LAN
  registration. The user supplies their account identifier and a fresh console
  Pair Device code locally. No Sony or Chiaki credentials are imported. UDP
  discovery binds local port 9295; extended replies are bounded and must come
  from the requested address/port. The encrypted response is validated and saved
  as a new DPAPI record; the pairing PIN is not persisted.
- `control.*`, `apollo_remote_connect`: session nonce/key derivation, encrypted
  control request and bounded incremental control frames with independent
  directional counters. The standalone user-triggered test opens the saved
  pairing, checks the server type/session identifier, replies to heartbeats and
  disconnects after a short observation. It sends no controller/microphone/media
  data, never invents a fallback session ID, and refuses a prohibition or login
  passcode request. An explicit stream test also negotiates and verifies fresh
  ECDH keys, authenticated stream metadata, acknowledgments and disconnect.
- `stream_messages.*`, `reliable_channel.*`, `stream_session.*`: bounded
  protobuf messages, fragmentation/reordering, finite retransmissions, sequence
  replay handling, authenticated ACKs and a single fresh-key session lifecycle.
- `feedback.*`, `usb_controller.*`: encrypted buttons/sticks/trigger reports and
  read-only overlapped input from one physical USB DualSense. The explicit
  manual test requires a Start click, releases input on stale reports and stop,
  and ends after two minutes. Motion/touch gestures, haptics and microphone are
  not forwarded. Media is discarded; use the TV or existing capture card.

`remote/bridge.*`, `script_output.*` and `output/bridge.h` integrate the transport
with Apollo's existing Swing/Aim/Green decision routing. Connection settings
select Titan or a saved Apollo pairing. Profile switches cancel queued/active
script work; writes serialize with cancellation. Physical hold generations,
frame deadlines and queue aging remain enforced. Existing per-product license
checks, signed packages and revocation callbacks remain in place; no development
bypass is enabled. Fishing still requires Titan.

Measurement-loss recovery distinguishes a waiting action from an already-started
Swing press. It clears waiting work and PCI immediately, while the committed
press finishes once within its original 40–600 ms bound. Expired queued
measurements follow the same rule. Explicit Stop/revocation, Circle, profile
changes, stale physical input and disconnect still cancel the press; an expired
hard-stop packet also cancels rather than suspends. Aim/Green remain fully
canceled by this recovery operation. No output deadline is extended.

Remote Play has a separate swing calibration registry and Auto Green timing
offset. Switching output disarms scripts. Existing Titan calibrations are not
automatically borrowed. The equipped Retro v4 product reference now loads without
a picker, using a separate +40 ms Remote Play default when no timing is saved.
Existing Remote Play adjustments remain intact. This remains a timing baseline,
not a relabeling of the original Titan measurements; details are available in
the timing-adjustment tooltip. Other models do not inherit that reference. See
[equipped calibration](apollo-auto-swing.md#calibrated-contact-size-mode).
No external Remote Play library is
linked. The installed normal Apollo and its profile remain untouched.

## Verification

Local Release discovery build and parser tests passed October 10. A real
unicast probe received a valid ready response from the owner's PS5, without
using a Chiaki process or library. Store live
addresses/console identifiers and raw replies outside Git.

Real native pairing succeeded on October 10 after correcting the local UDP port
and extended-reply handling. The test recorded `paired=true` after saving its
validated credential record through DPAPI. This proves registration and local
storage, not a connected controller session.

Twelve local Release CTest suites passed: `remote_discovery`, `remote_receiver`,
`remote_http`, `remote_credentials`, `remote_crypto`, `remote_registration` and
`remote_control`, `remote_datagram`, `remote_key_exchange`,
`remote_stream_crypto`, `remote_stream_session` and `remote_script_output`.
The existing `licensing`, `swing_controls` and `cv_window` checks also passed.
The integrated Release app built with the existing public licensing issuer and
both public trust pins, with `APOLLO_DEVELOPMENT=OFF`. Desktop/staged smoke and
customer controller/internal-tool distribution checks passed. Coverage includes NIST
AES-CFB/GMAC vectors, RFC HMAC vectors,
actual Windows DPAPI round trips/tampering, incremental framing and malformed
responses. Synthetic registration bytes match an independently compiled pinned
reference client. Session comparison covers all 1,024 selector combinations and
five counters each, including partial cipher blocks. Stream tests exercise a
synthetic PS5 peer through ECDH, encrypted launch JSON, reordered fragments,
sequence wrap, forged ACK rejection, retry exhaustion, manual feedback and
same-tick neutral-before-disconnect. Feedback fixtures also match the pinned
reference. These are local checks,
not GitHub CI or gameplay verification. No customer deployment occurred.

### Live connection checkpoint — October 11

The user resumed testing. Real encrypted control negotiation passed, including a
console heartbeat. The UDP transport on port 9296 then completed its initial
cookie handshake. The subsequent real stream test verified the console's key
signature, authenticated stream description, ten datagrams and five ACKs, then
disconnected cleanly. No controller input was sent by that test.
The current firmware supplies a 16-character length-prefixed session identifier;
the parser accepts bounded valid lengths and rejects conflicting identifiers.
A 50 ms worker-thread gap avoids racing the console's init/control handoff.
Diagnostics contain bounded structural facts, not raw authentication values.

`datagram.*` implements bounded framing and cookie negotiation. `key_exchange.*`
uses Windows CNG secp256k1 ECDH with peer-key HMAC verification. `stream_crypto.*`
implements the protocol's counter layout and rotating GMAC keys. Targeted local
tests passed, including synthetic pinned-reference comparisons, tampering,
counter boundaries and actual Windows cryptographic operations. These primitives
are now integrated into the standalone authenticated streaming session.

The user then connected a wired DualSense and explicitly started the separate
manual test. The read-only USB probe received 124 valid reports in 500 ms. The
user confirmed that D-pad left/right moved the actual PS5 home screen. This is
physical manual-input acceptance, not script gameplay/timing acceptance.
That two-minute session read 30,015 valid USB reports, received 636 authenticated
datagrams and 120 authenticated ACKs, then disconnected cleanly.

The non-secret result is written to
`%LOCALAPPDATA%/ApolloNativeRemotePlay/connection-test-status.json`, with a time,
running flag, control result and counts. Pairing records remain encrypted under
that local directory's `pairings` subdirectory; do not print or commit their
plaintext. The normal installed Apollo was not replaced. Resume by checking the
connection test result and the remaining integrated-app acceptance checks.
No push or CI is authorized by this checkpoint.

### Integrated local preview

The separate **Apollo Remote Play Preview** desktop shortcut opens the staged
app under `artifacts/native-remote-play/Apollo-Remote-Play-Preview-20261011` with
`%LOCALAPPDATA%/ApolloNativeRemotePlay/preview-profile-20261011` settings. Only
the local capture/model/layout preferences were copied from the normal profile;
sign-in is fresh. The shortcut selects the saved native pairing and waits for
the user's Connect PS5 action. Original installed binaries/settings were not
overwritten. Old copied internal-tool helpers were excluded before the final
staged distribution check. This is not a published or commercially cleared
customer release.

The initial preview omitted the capture runtime. The local preview now has a
`python-runtime` junction to this PC's existing verified Apollo Python environment.
Python 3.12.10, OpenCV 4.13.0 and NumPy 2.3.5 passed imports and an image-operation
check. This is a local development dependency, not a portable distribution.
The staged MLB detection imports also passed using that junction. The normal
runtime was not reinstalled or changed.

The user imported the matching Retro v4 calibration into the separate Remote
Play registry, with timing adjustment zero. The UI labels it as an imported
baseline not measured for Remote Play. Live Elgato capture passed at 1920 x 1080
with a 120 FPS target. After starting vision, the preview reported capture and
vision running, approximately 101 script FPS, detection preview with Auto Swing
off, and an available Enable Auto Swing button. This verifies integrated
licensed detection readiness, not a physical scripted swing or calibrated timing.

The user subsequently confirmed physical scripted swings through Remote Play,
mostly with Good timing, but reported two check swings despite a 600 ms hold.
Inspection found that the retryable stale-vision path called the Remote Play
hard cancel before sending a suspension packet; expiration of a queued update
also hard-canceled the active press. Both paths now preserve only a committed
bounded swing. Regression tests cover 600 ms duration, stale router frames,
expired queue entries, immediate PCI clearing, canceled waiting actions, and
Stop/Circle/disconnect/profile/expired-hard-stop cancellation. Four targeted
local suites and the Release app build passed. The updated preview was installed
after normal close; its staged smoke and distribution checks passed. The normal
Apollo executable hash remains unchanged. Existing user preferences, including
the now-selected 60 FPS capture mode, were retained. This launch enables the
existing local-only, size/time-bounded swing diagnostics for follow-up practice.
The user completed the follow-up practice test and reported full swings. Review
of 11 completed output holds in the local diagnostic trace found every sampled
transition interval consistent with the configured 600 ms duration. These are
GUI-sampled local output states, not exact wire timestamps or PS5 receipt times.
This records physical acceptance of the hold fix on this setup. Live Remote
Play revocation acceptance remains pending. No push, GitHub CI or host change
occurred.

## Next protocol work

1. The integrated preview reports PS5 connected. After the user redeemed a new
   Auto Swing key, its Account window independently showed the license verified
   for this PC. Licensed detection is running and the script-enable control is
   available. The user confirmed full physical swings after the recovery fix
   and follow-up practice test. No
   key/grant was created by this session. The matching Retro v4 calibration was
   explicitly imported as a Remote Play baseline; its original Titan timing is
   not a Remote Play measurement.
2. Extend acceptance to other controls, broader practice conditions and deliberate
   Remote Play revocation tests. Keep remote timing separate from
   the proven Titan calibration. Measure button-to-screen latency; discovery or
   network RTT is not a substitute.
3. Validate fresh browser sign-in and pairing through the integrated setup UI
   described below, then finish remaining controller features. Review
   licensing/provenance before any commercial distribution.

These are remaining tasks, not implemented features. Packet captures alone
cannot reveal every encrypted protocol detail, so they do not guarantee that
registration or input transport can be completed immediately.

## Integrated connection setup

The **Connection** dock has two sets of buttons: **PS5 / Xbox** and
**Titan Two / Remote Play**. Select the console, then its connection method.
Xbox selects Titan Two and disables Remote Play, which is currently PS5 only.
Selecting PS5 again leaves Titan selected until Remote Play is explicitly chosen.
The old dock ID is preserved, so saved layouts continue to work.

The selection is saved in `connection.json` with the existing PS5 pairing and
reconnect preference. Profiles without a saved console use the previous Titan
button-label choice; existing Remote Play profiles use PS5. Auto Swing takes its
button labels from this panel rather than a second selector in its own controls.
Titan console selection does not program the device's output protocol; configure
that and controller authentication in Gtuner. Scripts retain their existing
license/receiver checks and separate Titan/Remote Play timing.

**Setup** opens instructions for the selected method;
the menu's **Connection** action opens the same setup. Selecting Remote Play
without a saved pairing opens PS5 setup automatically. Changing the console or
method, or opening setup, stops the current capture/script session, releases
its run lease and disconnects its controller carrier; canceling setup leaves
scripts stopped. Titan and Remote Play never own an output session concurrently.
Changing an already-selected choice does nothing. A switch rejected while Titan
maintenance is busy keeps the confirmed selection. Selecting a connection never
arms a script; use Connect (or the existing Titan script-start preparation) and
enable output deliberately. Setup's optional Connect after saving remains available.

Remote Play has its own instructions, setup and connection button.
Titan memory slots and Xbox/Titan setup actions disappear in this mode,
including after Reset layout. Switching back restores the user's Titan slot
visibility. The dock retains its legacy object ID for saved-layout compatibility.

An existing saved PS5 can be selected immediately. **Set up another PS5** opens:

1. **Find PS5:** one bounded UDP discovery request per active private IPv4 LAN
   broadcast address, at most 16 local entries, 256 replies, 32 consoles and
   1.8 seconds by default. Replies must be on an eligible local subnet, use the
   PS5 discovery port/protocol and pass the existing parser. This does not wake
   consoles or scan ports. A private IPv4 entry is available if broadcasts are
   filtered. The PS5 must be awake with Remote Play enabled.
2. **Account:** open PlayStation authentication in the system browser. The user
   signs in and pastes Sony's final redirect address into the masked field.
   Apollo accepts only the exact HTTPS redirect endpoint and the state from its
   own current request, rejecting duplicates, wrong origins, fragments and
   malformed codes. The worker exchanges that code directly with Sony over
   verified TLS, with redirects disabled, bounded responses, timeouts and
   cancellation. The resulting eight-byte account ID is used for local pairing.
   Passwords and access/refresh tokens are never persisted or logged; no external
   account-lookup website is used. A known base64 account ID can be entered
   instead. This is a browser handoff inside the guided flow, not embedded Sony
   sign-in or an automatic custom-URI callback.
3. **Pair:** enter the eight-digit code from PS5 Settings > System > Remote Play
   > Pair Device. One explicit registration attempt stores a new current-user
   DPAPI record. It does not replace old pairings or save the PIN. Cancel before
   storage may still leave the client registered on the console; no rollback on
   the console is claimed. Pairing persists even if the final selector is canceled.
4. **Controller:** explicitly start a manual-only connection with receiver profile
   `None`. The user presses D-pad and confirms the TV responds. No scripted inputs
   are armed. Stop, leaving the test tab, transport changes, save/cancel and the
   two-minute limit end the test and release the connection. The physical
   controller and authenticated stream freshness checks still apply.

Save stores only selection, pairing UUID and the reconnect preference in the
profile's `connection.json`. **Connect after saving** is explicit. Optional
**Reconnect this PS5 when Apollo opens** makes one startup attempt; it never
retries indefinitely, wakes the console or enables a script. Old configurations
default to reconnect off. Saved pairing currently retains the PS5's LAN address;
re-pair if that address changes. No PSN password is needed for ordinary reconnects.

The connection panel omits the descriptive **Script readiness** checklist as of
the October 11 cleanup. Connection status and script controls provide their
existing status/error messages; per-frame license and output gates remain
authoritative. Swing calibration remains keyed by connection, model and
button; imported Titan timing is identified as a Remote Play baseline in the
timing-adjustment tooltip, without a calibration picker or file summary.
Green release delay and Aim lead/smoothing use separate Remote Play settings.
Changing connection disarms output and restores that connection's saved values.

The boundaries are `output::Bridge` (selected carrier), `remote::Bridge` (native
session/output lifetime), discovery/account/registration services (setup), and
`ConnectionDialog` (guided presentation). They remain statically linked; no DLL
ABI or dynamic-plugin compatibility claim is made.

Validation: Release build and ten targeted local CTests passed, covering callback
origin/state parsing, account-ID conversion, canceled requests, synthetic encrypted
saved pairing, setup guards, discovery boundaries, layout switching/reset, separate
timing, prior receiver cancellation/hold behavior and licensing. These tests do not
authenticate to Sony or send controller inputs. The browser exchange and fresh
pairing through this new UI require live user acceptance. Prior physical native
pairing, manual controls and full-swing tests are not a substitute for that check.

The preview was replaced after the user closed it normally. Its executable
matched the local Release build; the existing profile files and normal Apollo
executable were unchanged during replacement. The staged smoke test passed
(idle workspace, no generated data, layout round-trip and screenshot), together
with controller-source and internal-tool bundle checks. Rendered setup pages
and the Remote Play workspace were visually inspected; the connection pane
scrolls instead of compressing its button when space is limited. The desktop
control helper was unavailable, so no live-window automation or new physical
controller acceptance is claimed for this UI update. Local evidence is under
`artifacts/native-remote-play/setup-ui-20261011/` (ignored).

The account linking implementation references the public native-client identifiers
and endpoint sequence in pinned chiaki-ng `gui/include/psnaccountid.h` and
`gui/src/psnaccountid.cpp`. This is not an independently registered Apollo PSN OAuth
client or a clean-room claim; the existing reference/provenance limitations apply.

Release integration also recognizes the compiled `.pyd` versions of Auto Swing,
Aim Engine and Auto Green when selecting their Remote Play receiver. Source and
compiled entry points keep the same profile isolation; unrelated or unsupported
files do not select a receiver. Regression checks run without controller I/O.

The Windows Server 2022 CI run exposed a compatibility failure for the PS5's
128-bit GMAC nonce. That path now computes standard GHASH/J0 using Windows AES
primitives, instead of requiring the CNG GCM provider to accept a 128-bit nonce.
The 96-bit nonce path is unchanged. Independent full-tag vectors and the existing
120 protocol-reference cases verify identical authentication bytes; no tag or
authentication requirement is weakened. See NIST SP 800-38D, sections 6.3, 6.4
and 7.1, for the construction.

## Local observation helper

`tools/remote-play/Capture-ConsoleSession.ps1` prepares a 10–60 second Windows
Packet Monitor recording restricted to the chosen private PS5 address. It needs
administrator execution, refuses a pre-existing/unknown capture or filter list,
limits its file to 64 MB, stops in `finally`, and writes into a fresh local
directory restricted to the executing user and SYSTEM. It removes its filter
only if the filter list still exactly matches the one it created.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\remote-play\Capture-ConsoleSession.ps1 -ConsoleAddress <PS5-LAN-IP> -Seconds 45
```

While recording, reconnect the official Sony Remote Play client and leave the
console on its home screen. Do not enter passwords or purchase anything. Keep
ETL/PCAPNG files local; review only redacted structural facts in chat or Git.
The helper has passed syntax checking and a real elevated 45-second capture.
The first recording contained an established session, not its initial handshake;
all 15,403 captured packets were restricted to the console address. Packet Monitor
was independently confirmed stopped with no filters remaining afterward. Its
empty-filter check accepts the installed Windows output, `Packet Filters: None`,
while continuing to reject nonempty or unrecognized filter lists.

A second 45-second recording started before reconnecting Sony's existing paired
client. The client returned to the PS5 home screen. That recording contains 756
packets, all matching the console filter, and partial startup traffic:

| Observed transport | Structural observation | Limit |
| --- | --- | --- |
| TCP, console port 9295 | Two connections; HTTP 200 responses; one response includes `RP-Nonce` and `RP-Version` header names; a later connection includes an HTTP GET | The first request is missing from this capture. Header values and authentication material are private. |
| UDP, console ports 9296 and 9297 | Outbound datagrams during startup and the running session | This recording contains no inbound datagrams on these flows. Do not treat it as a complete transport trace. |
| UDP, console port 9297 in the first recording | Bidirectional established-session traffic | Existing-session traffic does not reveal how new pairing credentials are created. |

Packet Monitor reported stopped and its filter list empty after the second
recording. Neither recording is a fresh device registration: Sony reused its
existing pairing. These observations establish ports and limited message
structure, not key derivation, encryption correctness or Apollo session success.
Raw captures remain under the protected local capture directory, outside the
repository. No credential values or raw payloads belong in this document.

## Provenance and references

The initial investigation examined chiaki-ng's public headers and source before
the owner selected this implementation. This is **not a clean-room provenance
claim**. The owner subsequently explicitly permitted referencing Chiaki source.
The protocol reference is chiaki-ng v1.10.0, commit
`0c4a45df0cae2af2ba2daef84e881850b07038a3`. Its source is AGPL-3.0 with its
documented OpenSSL exception. This implementation includes public registration
parameters and the 1,024 session-selector bytes needed for PS5 key derivation,
referenced from `rpcrypt.c`; these are shared protocol data, not private customer
keys. Their origin is marked in source. The socket/parser/control implementations
are new and Windows CNG supplies the AES primitive. No Chiaki library or binary
is linked into Apollo's native test applications. A separate ignored reference
executable was used only to generate synthetic comparison digests.

Apollo receiver code comes from this repository's existing original GPC
receivers. This provenance statement is not clearance for proprietary commercial
distribution; review reference-source and included-data obligations before release.

- [Sony Remote Play setup](https://www.playstation.com/en-us/support/games/playstation-remote-play-on-pc-and-mac/)
- [Public discovery protocol reference](https://github.com/chiaki-ng/chiaki-ng/blob/v1.10.0/lib/src/discovery.c)
- [Registration protocol reference](https://github.com/chiaki-ng/chiaki-ng/blob/v1.10.0/lib/src/regist.c)
- [Cryptographic protocol parameters](https://github.com/chiaki-ng/chiaki-ng/blob/v1.10.0/lib/src/rpcrypt.c)
- [Control protocol reference](https://github.com/chiaki-ng/chiaki-ng/blob/v1.10.0/lib/src/ctrl.c)
- [Reference license](https://github.com/chiaki-ng/chiaki-ng/blob/v1.10.0/COPYING)
- [Microsoft DPAPI](https://learn.microsoft.com/en-us/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata)
- [SDL's public DualSense report layout](https://github.com/libsdl-org/SDL/blob/SDL2/src/joystick/hidapi/SDL_hidapi_ps5.c)
- [Microsoft Packet Monitor](https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/pktmon-start)

Third-party source history and any eventual distribution obligations need review
before commercial release. Renaming or mechanically translating another client
would not make it an independent Apollo implementation.
