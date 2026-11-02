# Reading the animated Pinpoint demonstration

Private local experiment, October 29, 2026. Nothing is published, and the main
Apollo Pinpoint menu remains hidden. Normal customer licensing, script packages,
models and execution hashes are unchanged.

## Current workflow: one pass, R1 / RB confirmation

The **Apollo Pitch Preview** shortcut uses the private viewer with `--assisted`.
It starts capture and connects to the matching **Apollo Pitch Lab v1.05** in
slot 1. Choose the pitch, aim with the left stick, then press **R1 / RB** to
confirm the cyan target and lock the current stick position. Let go of the
stick; Apollo performs one pitch. R1/RB remains a normal pitch-selection button.

Learning starts as soon as a clear neutral start and moving preview are visible.
Only **one observed timed route** is required. Its initial drawing and hold are
retained, then a separate 20 ms straight flick points at the confirmed cyan
position, with a 100 ms endpoint hold. Small top-marker shifts while its colour
changes remain part of the hold. The reader finishes on the first substantial
departure toward the cyan ring; it does not wait for the full flick, endpoint
dwell, animation reset, second loop or a previously memorized template.

Moving the cyan ring while reading does not discard the partial route. R1 can
be pressed before learning finishes: it locks the aim and completes that same
pass. Each press still requires fresh post-lock frames with a stable cyan ring
for 120 ms before replay starts. If the route is ready, this is a short target
confirmation, not another learning pass. The drawing and its release time stay
unchanged when rebinding the target. The earlier session-memory implementation
and Relearn button are removed; no saved motion file supplies execution authority.

One pass includes the first demonstration's hold to measure release timing; it
does not invent a new pitcher's timing after seeing only the initial drawing.
Starting capture halfway through a route, losing frames/HUD, or an ambiguous
target can require a fresh start. Switching pitches clears preparation when
the HUD disappears. **Read pitch preview** resets observations explicitly.

R1/RB is the physical right bumper. It must be released after enabling or
pitch selection before a fresh press can lock aim. R1 again, Circle/B, manual
right-stick input, stale input/capture and receiver loss still cancel.

Confirmed aim is now fixed until completion or explicit cancellation. Letting
go of the left stick, spring rebound through centre and later left-stick motion
do not cancel or redirect the pitch. To adjust the position after locking,
cancel with R1 or Circle and aim again. Non-finite/out-of-range controller data
still stops output. This removes the old directional release heuristic that
could mistake a normal physical release for manual override.

Private **APPL/6** packets pair only with v1.05. The receiver consumes R1 only
while the selected-pitch HUD owns assisted readiness or a locked gesture; menus
pass through normally. Existing 80 ms receiver expiry, 30-second aim bound,
5.5-second gesture bound, native stale-frame/input checks and stop behavior
remain. Native validation requires the single-pass provenance, complete timed
route and bounded generated flick; old two-loop fixture profiles remain readable.
Rejected profiles now show their error and release output rather than waiting
silently for a readiness state that cannot arrive.

The private viewer retains a separate **Last attempt** message across subsequent
readiness/menu updates. A cancellation no longer disappears on the next output
tick. Its existing local `assist-last-event.json` also keeps up to 200 input
samples at 10 ms intervals from the latest attempt, including the lock and
finish samples. This is a bounded in-memory trace written on the existing disk
worker at lock/start/finish, not continuous capture or uploaded telemetry.
It distinguishes analog movement at cancellation from a missed R1 press.

The earlier R2 build logged a lock followed by manual-aim cancellation; the
owner confirmed they released the stick, then corrected the intended button
to R1. The original event lacked input samples, so its exact rebound cannot
be reconstructed. Local fixtures now reproduce centre crossing and rebound
while reading and replaying, verify unchanged locked output, and retain
explicit cancellation. The reader still uses one timed pass. Three focused
CTests, 26 reader tests and staged smoke verification pass. New physical-R1
gameplay acceptance remains unverified; the earlier R2 practice result below
is retained as historical evidence for the drawing logic.

Installed viewer: `%LOCALAPPDATA%\ApolloProject\PitchLab\20261029-one-pass-r1`.
The shortcut retains the existing 1.2 drawing scale and -50 ms release correction;
these are this practice setup's tuning, not universal pitcher defaults. It has
no automated practice or pitch-selection arguments. The separate explicit
`--practice-once --assist-practice` test uses one synthetic R1 edge; adding
`--assist-prepared` waits until background learning completes first. Ordinary
capture remains bounded to six hours and test recording to 45 seconds.

### Current verification

Twenty-six reader tests and three focused CTests cover first-pass readiness,
independent/moving targets, retention through an early lock, top-marker drift,
partial/static observations, invalid targets, capture loss, lock epochs, analog
trigger hysteresis, native route validation, cancellation and receiver deadlines.
Receiver installation checks slot metadata and preserved slots 2/3; it does not
claim bytecode readback.

Final live Skubal four-seam attempt 4 learned one pass from an empty reader,
aimed at (+0.40, -0.20), then started the real gesture **160.46 ms after synthetic
R2 confirmation**. The game showed **Perfect, 97% accuracy, 0.01 s Early and
0-degree direction**. The trace and profile identify `single-pass-route` and
`loops: 1`; no saved motion was read. This verifies the prepared confirmation
path on this setup, not a guarantee that an unobserved pitch starts in 160 ms.
Physical R2 remains unverified; the earlier owner-reported R1 result does not
count as a physical R2 test.

Attempts 1-3 remain in local evidence. Attempt 1 completed but was 0.09 s Early
because the small top-marker shift was mistaken for the final departure.
Attempt 2 held aim without throwing: the old release-correction validator
rejected the newly preserved marker-drift interval. It was closed normally;
validation now accepts that interval and reports errors immediately. Attempt 3
completed with 94% accuracy / 0.04 s Late / 0 degrees at (-0.35, +0.20), exposing
the provisional 60 ms generated flick as too slow. The final independent flick
is 20 ms, as validated by attempt 4. Evidence remains under ignored
`artifacts/one-pass-practice-*`; no captures or device details are committed.

## Historical implementations and retained evidence (superseded)

The remaining sections record earlier two-loop/R1 and session-memory experiments.
Their controls, learning requirements and staged paths are historical. Use the
current workflow above; their individual gameplay results are not evidence for
the new single-pass/R2 implementation.

## Manual assisted mode

The **Apollo Pitch Preview** desktop shortcut opens the separate private viewer
with `--assisted`. It starts capture, connects to Titan, selects the existing
matching Pitch Lab receiver in slot 1 and enables assisted readiness. It does
not select a pitch, move either stick or throw without the user's new R1/RB
press (or the preview's **Lock aim and pitch** button).

1. Choose a pitch in the game. R1/RB keeps its normal action in the pitch menu.
2. When the animated pitching preview is visible, use the left stick to aim.
3. Press R1/RB to lock the current physical stick position, including centre.
4. Let go of the left stick. Apollo holds the same output, validates the live
   target and performs one pitch. It learns the demonstrations while you aim,
   so an already prepared pitch does not reread two loops after R1.

A held button at startup or used to select the pitch cannot start the cycle.
The button must first be released under the visible preview, then pressed
again. After pitching, the old HUD must disappear and a new pitch context must
appear before another deliberate press is accepted. The reader receives a
unique lock epoch on each press; only new frames can acknowledge it. A prepared
profile alone cannot start a gesture without post-lock validation.

### Remembered drawings and live endpoints

The reader now separates the reusable drawing/timing from the cyan endpoint
across pitches. Two complete matching live loops first establish a motion for
the current pitcher/setup. Up to sixteen verified motions remain in memory for
the reader session. A vanished HUD clears the current pitch authorization but
does not discard those templates. No saved library file is loaded as authority.

On the next pitch, a fresh demonstration must begin from its observed neutral
reset, match the entire initial drawing at the observed speed, then hold for at
least 180 ms at the learned drawing endpoint. Only one template may fit the
observations; compatible longer drawings and profiles with different release
timings veto an early choice. A matching motion supplies its verified drawing
and timing while the final downswing follows the newly detected cyan ring.
The existing 120 ms post-lock target check, native freshness deadlines and
cancellation controls still apply. New contradictory motion revokes a recalled
profile before output starts. Unrecognized/ambiguous patterns use full learning.

Recognition may anchor on an 80 ms neutral dwell when only part of the centre
pause remains visible. Such a path is marked recall-only: it cannot teach a new
template or count toward the two complete-loop requirement. New learning keeps
the original 220 ms neutral boundary. Guide geometry survives a menu while
current authorization is cleared, avoiding repeated full-circle searches. A
missing HUD is rechecked at most every 250 ms for relocation.

White-dot samples are read independently when the dark HUD and coloured rim
remain visible. An unresolved circle fit may retain the last target for up to
100 ms solely to preserve observed drawing samples; the lock check still
requires an actual clear target, and never accepts that fallback. Missing-dot
grace remains 50 ms. Native frame/controller/packet deadlines are unchanged.

This skips the long demonstration hold, final release and second full loop for
a known motion. It may still wait for a new drawing to begin if the preview was
already midway through its stationary hold. It does not predict unseen future
windup timing: click **Relearn pitches (pitcher or speed changed)** when changing
pitcher, difficulty or animation speed, then enable pitching again. That button
clears all session templates. Capture-resolution changes also clear them. This
is not automatic pitcher identification, nor proof of universal pitch timing.

Ordinary capture now lasts up to six hours instead of stopping after ten
minutes; closing the preview still stops capture/output. Only the latest preview
image/status is kept during normal use. Motion memory is bounded and is cleared
when the reader/application closes. Automatic test captures remain bounded to
45 seconds of video and the existing 90-second readiness deadline.

Thirty-four Python tests and three CTests passed. Fixtures include recognition
before the first complete loop ends, moved cyan targets, changed drawing/speed,
common-prefix and release-timing ambiguity, mid-hold/static frames, forgotten
memory, resolution changes and revocation when later motion contradicts a match.
The explicit `--assist-recall` practice flag requires the existing assisted-test
flags. It learns first, resets only the current observations while retaining
session templates, then injects an early synthetic R1 and records the actual
recognition and R1-to-motion times. The test learns at centre, then moves the
aim to its requested location after resetting observations. It is not part of
the normal shortcut.

Live Skubal four-seam attempt 5 recognized a remembered drawing after 684 ms of
fresh drawing samples and started output **945.26 ms after the synthetic R1**.
The game showed **Perfect release, 94% accuracy, 0.01 s Early and 0 degrees** at
the changed target (+0.40, -0.20 left-stick output). Attempt 4 also completed at
(-0.35, +0.20), with Perfect / 100% / 0.03 s Early / 0 degrees, but waited five
seconds because it missed the neutral boundary. The recall-only short anchor
fixed that missed-start case in attempt 5. These are individual practice results,
not a universal sub-second guarantee: arriving during a demonstration's long
hold may still require waiting for its next drawing.

Attempts 1-3 did not throw and remain in local evidence. They exposed ring-fit
loss, a PS5 party overlay pausing the demonstration, and a synthetic test edge
occurring before readiness. The test now waits for the same intent-ready state
as a physical press. The party overlay was dismissed with one bounded Circle
press, without leaving the party. Evidence remains only in ignored
`artifacts/memory-assist-practice-*`. No customer app, CI, host or public release
was changed.

### Faster R1 response

The initial implementation reset all observations on R1 and also waited for the
demonstration dot to return to centre. The updated reader retains complete or
partial observations from before the press. Once two matching demonstrations
have established the current pitch, moving the cyan aim ring updates its release
target while retaining the verified drawing and timing. Partial paths are
discarded when aim changes; a subsequent complete loop must still match the
prepared drawing and release deadline. HUD loss, invalid frames and capture gaps
invalidate the current preparation. This earlier optimization retained nothing
across a disappeared HUD; the session-memory update above now recognizes a
fresh drawing against the retained templates.

Each R1 press starts a new epoch and requires at least 120 ms of continuous,
clear frames with a stable target matching the prepared profile. The native
host still checks fresh capture/controller data and the matching receiver.
Assisted pitching can then start independently of the demonstration animation's
phase; the actual stick gesture starts the real pitch clock. The older manual
R3 flow still waits for the demo's neutral reset. If the new pitch has not yet
been learned, its first two matching loops are still required. **Pitch ready**
shows that background learning is complete; this is not an instant-start
guarantee for a newly selected pitch or ambiguous capture.

Twenty-four Python tests and three CTests cover preparation across aiming,
HUD/capture loss, changed drawings, post-lock validation and non-neutral assisted
starts. The explicit `--assist-prepared` test option (only valid with
`--practice-once --assist-practice`) waits for preparation, then injects one
synthetic R1 edge during a non-neutral demo phase. It is absent from the desktop
shortcut. `assist-last-event.json` and `practice-result.json` retain the measured
`lockToMotionMs`, distinguishing actual post-press latency from initial learning.

Live prepared attempt 3 started its gesture **159.12 ms after the synthetic R1
edge**, during an active demonstration phase. The Skubal practice pitch received
**Perfect release, 70% gesture accuracy, 0.01 s Early and 0-degree direction**.
This demonstrates reduced start delay, not improved drawing accuracy or a timing
guarantee for every pitch. The first two attempts did not throw: the test's
simulated aim initially returned to neutral before its lock, and a short ring
occlusion invalidated preparation. The test now holds its synthetic aim until
the lock. The reader retains preparation for at most the existing 50 ms grace
when coloured evidence remains at the prior ring position, while lock validation
still refuses missing or ambiguous targets. Extended loss clears preparation.
All attempts are retained under ignored `artifacts/fast-assist-practice-*`.
This update is staged locally; no customer release or GitHub CI was run.

Press R1/RB again or Circle/B to cancel. Manual right-stick input, a changed
left-stick direction, or new left-stick movement after releasing it also cancels.
Returning the stick toward centre after locking is allowed. Capture over 100 ms
old, controller input over 75 ms old, a 75 ms output-timer stall, receiver loss
or disconnect cancels. Reading has a 29-second limit. The receiver independently
expires output after 80 ms and bounds held aim to 30 seconds and a gesture to
5.5 seconds. Stop and changing tuning disable pitching entirely.

This uses private **APPL/4**, **Apollo Pitch Lab v1.03**. Full physical left-stick
range (-1 to +1 per axis) is supported for manual locks; automatic test aiming
remains limited to +/-0.6. Ready/locked packets suppress R1 only while the
selected-pitch HUD owns that button and the packet lease remains fresh. Menu
frames immediately stop suppression. The receiver was installed in slot 1;
slots 2 and 3 were preserved. Customer receivers were not changed.

The updated viewer lives at
`%LOCALAPPDATA%\ApolloProject\PitchLab\20261029-motion-memory`. The shortcut uses the
existing private Python environment, 1.2 drawing duration and -50 ms release
correction from prior practice. Those are setup-specific tuning, not universal
pitcher defaults. Clear **Manual assisted mode** to use the older explicit
R3/button replay flow. `--assisted` never programs a slot or runs an automated
pitch. The separate `--practice-once --assist-practice` flags explicitly exercise
the same state machine with a synthetic R1 edge and remain absent from the
desktop shortcut.

For the original assisted update, seventeen Python reader tests and three focused CTests passed. Native fixtures
cover startup/held buttons, pitch-menu passthrough, full-range/centre locks,
stick release, fresh-profile requirements, cancellation, timeouts, stale input,
and receiver suppression/TTL. A live assisted Sweeper cycle in MLB 26 held
left-stick output at (-0.35, +0.30) after the simulated input returned to neutral,
read fresh loops and completed with **Perfect, 97% accuracy, 0.02 s Early and
0-degree direction**. The maximum sampled output-tick gap was 6.11 ms. This was
a synthetic R1 edge through the assisted state machine. The owner subsequently
reported the physical R1 workflow working well. The game's result was inspected from local video, not automatically
graded by Apollo. Local evidence is in `artifacts/assist-practice-01`; the viewer
also writes a bounded `assist-last-event.json` for the most recent lock or finish.
This is a local development check, not full release or Xbox acceptance.

## Location-aware update

The reader finds the actual cyan release ring, including moved aim locations.
Circle fitting uses coloured rim pixels and circumference coverage to reject
bent cyan trails. The outer-rim marker is normalized by direction. At most 50 ms
of dot-only animation ambiguity can be bridged while the HUD and ring remain
visible; no missing points are invented, and output freshness is unchanged.

Two agreeing two-dimensional demonstrations are separated into drawing, final
hold and release. Changing location discards the old recording. Once pitching
starts, its target is frozen because the game adds pulsing arcs around it;
fresh video still verifies coloured evidence there. The final movement follows
that target, while the drawing remains unchanged. Stable physical left-stick
aim is supported; changing it during the gesture cancels output.

The game resets location when the left stick is released. Explicit practice
commands therefore hold the selected aim during observation and pitching.
The earlier private APPL/3 receiver v1.02 added separate button, held-aim, gesture and
combined-aim/gesture modes. The TTL remains 80 ms. Selection has a 150 ms ceiling,
aim preparation has a 29-second host / 30-second receiver ceiling, and the
gesture has a separate 5.5-second receiver ceiling. Other Titan slots are kept.

`--select-pitch cross|circle|triangle|square|r1` addresses the five observed menu
buttons. `--aim-x` and `--aim-y` are bounded stick values from -0.6 to +0.6, not
calibrated strike-zone coordinates. `--observe-only` records without a right-stick
gesture. Those actions require an explicit automated test; ordinary startup
sends none. The viewer lets the user label recordings and tune drawing duration
(0.7 to 1.4) separately from release correction (-200 to +200 ms). A larger
drawing multiplier slows the drawing but shortens the hold to preserve release
time. Changing tuning disarms output.

Local `library/` records retain the label, observed-motion fingerprint, target
and tuning. The fingerprint is not automatic pitch-name recognition. The viewer
always rereads the live demonstration; it does not blindly reuse saved timing.
Unattended pitch selection/location strategy remains future work.

### Live evidence

All five Ohtani pitch types completed at varied held locations in MLB The Show 26
through PS5, Titan Two and Elgato 4K S. These are individual practice results,
not reliability rates or guarantees for other pitchers:

| Pitch | Drawing duration | Accuracy | Timing | Direction | Grade |
| --- | --- | --- | --- | --- | --- |
| Four-seam | 1.2 | 97% | 0.00 s | 0 degrees | Perfect |
| Sweeper | 1.2 | 100% | 0.00 s | 0 degrees | Perfect |
| Slider | 1.1 | 97% | 0.02 s Early | 0 degrees | Perfect |
| Curveball | 1.2 | 90% | 0.00 s | 0 degrees | Perfect |
| Sinker | 1.2 | 76% | 0.02 s Early | 0 degrees | Perfect |

Failed and timed-out attempts are retained. They exposed attached trails,
dot-reset transitions, bent-line false circles, the need to hold aim and pulsing
live targets. A later slider attempt cancelled on a measured 150 ms output-loop
pause, despite 97% drawing accuracy. Status-file writes now run on a separate
worker and preview-image painting pauses during the gesture. One subsequent
complete replay had a maximum measured tick gap of 5.99 ms. The stale-output
guard remains enabled; this is not a real-time scheduling guarantee. That run's
30-second video cap missed its final grade, so no release grade is claimed for
it. Evidence capture now covers up to 45 seconds to include the result after a
longer observation period. The final slider repeat completed with 97% accuracy,
0.02 s Early, 0-degree direction and a Perfect grade, with a 6.32 ms maximum
measured tick gap. Earlier slider tuning at 1.2 had 79% accuracy / Good; both
results are retained. The table records successful individual attempts and
must not be interpreted as every attempt succeeding.

The location-aware viewer is staged separately under
`%LOCALAPPDATA%\ApolloProject\PitchLab\20261029-location`. **Apollo Pitch Preview**
opens it with output off and initial four-seam tuning of 1.2 / -50 ms. Other
pitches can need different values. Sixteen focused Python tests and three CTests
passed. No CI, publication, backend, license or customer-package change occurred.

## Initial experiment and retained evidence

The live Elgato feed from MLB The Show 26 showed the four-seam demonstration
moving down from centre, up to the top, holding, and snapping down to release.
The old fixed upward-only gesture does not reproduce that demonstration.

`tools/pinpoint_lab/preview_reader.py` detects the dark circular guide and lower
teal target in the upper middle of the frame. It reads the thick white marker,
rejects ambiguous markers, records normalized positions with capture timestamps,
and requires two complete matching loops. Presentation dwell after the release
is shortened to 100 ms of the observed endpoint. No model training or preset
pitch trajectory is involved. Missing guides, changed dimensions, reversed
timestamps or capture gaps clear the learned candidate. Camera-specific guide
placement and a lower-hemisphere teal target are current assumptions, not universal MLB
interface support.

During a triggered pitch the learned path is frozen. Live frames validate the
dark guide and lower teal target independently of the demonstration's white
marker, which can change appearance during input. The first live attempt exposed
that distinction: its output stopped after about 235 ms when demonstration
tracking invalidated the profile. The game reported Very Late. That failed
attempt is retained, not counted as successful gameplay.
The second attempt exposed a NumPy boolean at the Python/JSON boundary, stopping
capture and cancelling output after approximately 75 ms. Explicit JSON boolean
serialization is now covered by the reader fixture; worker error text is retained
locally for diagnosis.

The separate `apollo_pinpoint_preview` executable interpolates the learned path
in C++ every 5 ms. In its original unassisted mode it requires an explicit enable
and one fresh R3 press/button click while the demonstration dot is centred.
Holding R3 does not repeat. Assisted mode is described above.
Circle/B, manual right-stick movement, receiver/connection loss, a 75 ms scheduler
gap or 100 ms-old video cancels output. The original APPL/3 packets used the
Apollo Pitch Lab v1.02 receiver; the current APPL/4 receiver is v1.03. The
independent TTL remains 80 ms. No automatic
pitch selection or aiming is performed in the ordinary viewer. Guide loss
during the real pitch also stops output.

The target is disabled by default. CMake rejects enabling it without both Debug
and APOLLO_INTERNAL_TOOLS. It is a separate owner experiment with no account
client and is never linked into Apollo or included in its customer packaging.
This does not relax customer licenses or register a new commercial descriptor.

## Local use

For assisted mode, use the desktop shortcut and the steps above. To use the
original manual replay flow, clear **Manual assisted mode**. Launch the
laboratory with `--python <private-interpreter> --reader
<preview_reader.py> --reports <local-folder>`. Stop the normal Apollo capture so
the Elgato can be opened. **Read pitch preview** records two demonstrations,
with controller output off. Prepare the private Apollo Pitch Lab receiver in Titan
slot 1, then **Connect Titan / select installed Pitch Lab slot 1**. Explicitly
enable and press **Pitch once** or R3 when the dot resets to centre. Hold your
left-stick aim through the gesture. Relearn after changing pitch, location or
pitcher. Stop immediately if the game's motion differs.

The viewer retains one local preview JPEG, the latest learned trajectory and
bounded status files. It has no upload endpoint. Local captured evidence and
account/device data do not belong in Git. The original recording used for
development remains in ignored artifacts only.

The explicit `--practice-once` laboratory command starts capture, connects to an
already-installed matching receiver, waits for two loops and hands-off physical
input, and sends one pitch at the neutral reset. It never programs a slot or
retries a failed attempt. The readiness deadline is 90 seconds. It records at
most 45 seconds of local video plus desired/observed Titan stick samples, then
stops and closes five seconds after completion/cancellation. This command is for
an owner-authorized live test only and is not a default startup behavior.
`--select-four-seam` additionally makes one 100 ms Cross/A press after a fresh
capture and neutral handshake, with physical input at rest. Use only after
visually verifying the game's four-seam selection screen. The private receiver
independently limits this button action to 150 ms and rejects analog values in
that mode. The normal customer receiver/protocol is unchanged. Existing slot 1
is reviewed before an explicit lab installation; other slots are preserved.

`--release-offset-ms` provides an explicit local correction, limited to +/-200
ms. Negative values release earlier. It changes only the longest observed
stationary hold before the final release, preserving the drawing trajectory.
It refuses profiles without such a hold. The default remains zero; a correction
measured for one pitcher/setup is not a universal default.

Live attempt 3 completed the full motion. Its video showed 80% accuracy, 0-degree
direction and **0.05 s Late / Just Late**. With a -50 ms release correction,
attempts 4 and 5 completed and both showed **0.00 s timing error, 0-degree
direction, and Good pitch release**. Their gesture accuracy was 77% and 80%,
respectively. These were real MLB The Show 26 practice pitches with Shohei
Ohtani's four-seam, PS5 through Titan Two, and Elgato 4K S at 1080p/60. The
uncorrected and failed attempts remain in local evidence. Good is not Perfect;
gesture accuracy still needs improvement and two corrected attempts do not
establish reliability for other pitchers or pitches.

The original tested executable and reader were staged under
`%LOCALAPPDATA%\ApolloProject\PitchLab\20261029-9eb78f5`. The local **Apollo Pitch
Preview** desktop shortcut opens this isolated viewer with output off, using
the existing private PoseLab interpreter and the measured -50 ms correction.
It does not pass the automatic-practice or pitch-selection flags. The private
Pitch Lab receiver occupies Titan slot 1; the prior slot metadata and installer
receipt are retained locally, and slots 2 and 3 were preserved. Normal Apollo
was closed normally to release the exclusive capture/PROG connections.

## Verification and limits

The real 716-frame, approximately 12-second recording produced two matching
demonstrations and a 191-point, 3169 ms trajectory. Reading that video caused no
controller output. Python fixtures exercise marker-versus-line separation,
ambiguity, missing targets, static scenes, repeated/changed demonstrations and
clock gaps. Native fixtures cover profile validation, horizontal encoding,
single-press execution, stale video, disconnects, duplicate sequences, scheduler
stalls and manual cancellation. The disconnected Qt smoke test opens no hardware.

The original eight Python tests and three CTests passed; the current reader suite
has seventeen tests. A separate customer Release
configuration correctly refused the private preview target. The staged EXE's
SHA-256 matches the tested build, and its disconnected launch passed with the
build-tool directories removed from PATH. No customer rebuild, CI run, push,
backend/license change or public release was performed.

Physical gameplay was checked only for the setup above. These checks do not
prove perfect gesture accuracy, other pitcher windups, untested pitches, Xbox,
Remote Play, or universal camera support. The guide's tutorial timing can differ
from the real windup; the local correction is not a customer default. The
practice JSON deliberately leaves `gameplayGradeVerified` false because the
application does not yet read the game's result automatically; the grades above
were independently reviewed from the retained game video. All attempts ended
with controller output off.
