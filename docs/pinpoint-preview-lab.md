# Reading the animated Pinpoint demonstration

Private local experiment, October 29, 2026. Nothing is published, and the main
Apollo Pinpoint menu remains hidden. Normal customer licensing, script packages,
models and execution hashes are unchanged.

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
The private APPL/3 receiver v1.02 supports separate button, held-aim, gesture and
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
in C++ every 5 ms. It requires an explicit enable and one fresh R3 press/button
click while the demonstration dot is centred. Holding R3 does not repeat.
Circle/B, manual right-stick movement, receiver/connection loss, a 75 ms scheduler
gap or 100 ms-old video cancels output. Its current private APPL/3 packets use the
Apollo Pitch Lab v1.02 receiver, whose independent TTL is 80 ms. No automatic
pitch selection or aiming is performed in the ordinary viewer. Guide loss
during the real pitch also stops output.

The target is disabled by default. CMake rejects enabling it without both Debug
and APOLLO_INTERNAL_TOOLS. It is a separate owner experiment with no account
client and is never linked into Apollo or included in its customer packaging.
This does not relax customer licenses or register a new commercial descriptor.

## Local use

Launch the laboratory with `--python <private-interpreter> --reader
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
has sixteen tests. A separate customer Release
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
