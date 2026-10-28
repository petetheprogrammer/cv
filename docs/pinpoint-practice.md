# Pinpoint practice (local implementation, not a published release)

The main Apollo menu entry is hidden at the owner's request as of October 27,
2026. The engine and saved settings remain intact. The instructions below
describe the earlier preview; this menu-only change does not publish an update.

The first implementation targets **MLB The Show 26, Pinpoint, four-seam
fastball, Titan Two**. The player chooses the pitch and aims it. R3 or **Pitch
once** performs one upward right-stick gesture, holds for the calibrated visual
release cue, then drives the right stick down for a bounded release. Holding R3
does not repeat. Other pitch shapes, automatic pitch selection, pitch-location
selection, PS5 Remote Play and pitcher-independent timing are not implemented.

The game's official manual describes selecting/aiming a pitch, tracing its
gesture and synchronizing motion with the release icon:
https://mlb26.manual.theshow.com/en/controls-pitching.html
The straight four-seam implementation and all timing require physical practice
acceptance; the manual does not certify Apollo's controller sequence.

## Practice setup

1. Select Titan Two in Apollo and start the normal game capture.
2. Open **Pinpoint practice**. Other script output is disarmed and vision stops;
   the capture device remains open. The existing Auto Swing/MLB product license
   and exact signed native descriptor are required. A different script license
   cannot authorize pitching. No automatic startup arming is saved.
3. Press **Connect Titan and prepare slot 1**. This uses the existing controlled
   slot-1 installer and verifies the active Apollo Pinpoint v1.00 receiver.
4. Pitch manually. Freeze recent capture, choose the frame showing the desired
   release marker, and drag a small box around that marker. Save the cue and
   practice timing. Defaults are provisional: 350 ms upward gesture, 100 ms
   minimum hold, 100 ms downward release and a 4-second cue timeout.
5. With the same pitcher, camera and capture setup, enable practice. Select and
   aim a four-seam, release R3, then press R3 once. Use Circle/B, move the right
   stick, or press Stop to cancel. Output cancellation restores physical input;
   it cannot undo a pitch already begun in the game.
6. Close pitching before starting Auto Swing or another script. Starting the
   normal script prepares its normal receiver again through the existing flow.

Only a 32x32 RGB release-cue sample, normalized rectangle, dimensions and bounded
timings are saved locally in `pinpoint-practice.ini`. The recent JPEG history is
memory-only. Account passwords, licenses and full captures are not written into
the profile or sent to a new service. The user must recalibrate when the pitcher,
camera or source changes. Capture dimensions are checked automatically.

## Output and access boundaries

The native protected runtime includes the pitching engine in its implementation
hash. Existing published Auto Swing descriptors do **not** authorize this new
binary. Stage a new signed descriptor and register its exact version/hash using
the normal reviewed host operation before a licensed physical preview. Do not
reuse the old descriptor, modify grants, or turn on APOLLO_DEVELOPMENT.

Every native pitching step and visual observation checks the device-bound lease.
The separate APPT/1 receiver accepts only neutral-session handshake, increasing
sequences, bounded analog values and an 80 ms TTL. It independently cancels on
physical Circle/B, manual right-stick movement, malformed/replayed commands,
TTL expiry and an action watchdog. Native scheduling cancels after a 75 ms gap;
capture is rejected at 150 ms age. Two distinct fresh cue matches are required
after the minimum hold; no blind timeout-to-release fallback exists. Exact
receiver identity is checked again by the native bridge when queuing/writing.

Cue matching is a first practice experiment, not a general game-state detector.
Other screens can resemble a saved cue, and video/USB latency and pitcher windup
can affect accuracy. Enable it only while deliberately testing the chosen pitch.
Measured gesture accuracy and game release grades remain unverified.

## Local verification

`pinpoint` executes synthetic cue/frame traces against the native engine and
the actual shared GPC receiver header. It covers trigger-release edges, cue
matching, timeout, fresh timestamps, changed geometry, duplicate frames, manual
override, replay, checksums, sequence ordering, TTL and watchdog overflow.
`pinpoint_controls` uses an isolated offscreen profile without sign-in or USB.
`mlb_runtime` covers signed package/device/lease enforcement and exclusive
pitching versus swing execution. Controller distribution tests compile the real
receiver and keep source out of customer bundles. These are local software
checks; physical Titan/console acceptance is a separate user-triggered step.

Final Pinpoint commit `25d01e9` compiled and passed all 16 selected local CTests
in run `261026055431-a8a23c`; the 10 controller distribution Python tests also
passed. Coverage includes the real native protected-runtime checks, actual
receiver header, controls, app smoke and layout restart. The initial commit also
passed 14 selected tests in `261026054749-981265`. Additional Auto Swing difficulty
changes are tracked separately in `auto-swing-difficulty.md`.
The combined difficulty/Pinpoint preview at `609a8c6` subsequently passed 19
selected CTests and its separately staged bundle smoke test. Its exact signed
Auto Swing descriptor was registered for local practice on October 26, without
changing licenses, backend services or the public release. See
`auto-swing-difficulty.md` for the preview and registration evidence. No GitHub CI
or customer publication was performed; physical pitch accuracy remains unverified.
