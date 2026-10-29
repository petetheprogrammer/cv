# Reading the animated Pinpoint demonstration

Private local experiment, October 29, 2026. Nothing is published, and the main
Apollo Pinpoint menu remains hidden. Normal customer licensing, script packages,
models and execution hashes are unchanged.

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
placement and the lower teal target are current assumptions, not universal MLB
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
gap or 100 ms-old video cancels output. Its private APPL/1 packets use the
Apollo Pitch Lab v1.00 receiver, whose independent TTL is 80 ms. No automatic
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
enable and press **Pitch once** or R3 when the dot resets to centre. Relearn
after changing pitch or pitcher. Stop immediately if the game's motion differs.

The viewer retains one local preview JPEG, the latest learned trajectory and
bounded status files. It has no upload endpoint. Local captured evidence and
account/device data do not belong in Git. The original recording used for
development remains in ignored artifacts only.

The explicit `--practice-once` laboratory command starts capture, connects to an
already-installed matching receiver, waits for two loops and hands-off physical
input, and sends one pitch at the neutral reset. It never programs a slot or
retries a failed attempt. The readiness deadline is 90 seconds. It records at
most 30 seconds of local video plus desired/observed Titan stick samples, then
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

The exact tested executable and reader are staged under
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

Eight focused Python tests and three CTests passed. A separate customer Release
configuration correctly refused the private preview target. The staged EXE's
SHA-256 matches the tested build, and its disconnected launch passed with the
build-tool directories removed from PATH. No customer rebuild, CI run, push,
backend/license change or public release was performed.

Physical gameplay was checked only for the setup above. These checks do not
prove perfect gesture accuracy, other pitcher windups, other pitches, Xbox,
Remote Play, or universal camera support. The guide's tutorial timing can differ
from the real windup; the local correction is not a customer default. The
practice JSON deliberately leaves `gameplayGradeVerified` false because the
application does not yet read the game's result automatically; the grades above
were independently reviewed from the retained game video. All attempts ended
with controller output off.
