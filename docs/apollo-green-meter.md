# Apollo Green Meter receiver and feedback contract

October 10 local customer implementation: Auto Green requires its own key and
signed native package. The customer adapter measures pixels; release planning
runs through the licensed native boundary and still needs fresh physical hold
input. See [separate script licenses](licensed-products.md) for deployment and
live acceptance still required before customer release.

The original [Apollo Green Meter GPC2 script](../gpc/apollo_green_meter.gpc)
releases a physically held Square after Apollo observes a shot meter and sends
a valid release deadline. It never creates a button press or changes another
control. The reusable [receiver header](../gpc/include/apollo_meter_receiver.gph)
owns validation, heartbeat expiry, shot identity and the release latch.

The visual target stays in Python. The current sender measures the complete
bar's inner top, white-fill progress and remaining time without requiring a
green zone. That changes the meaning of visual contact, not APMG v1 or the
receiver's countdown and cancellation rules. Updating the detector therefore
does not require reinstalling slot 3. See the [vision guide](green-meter.md)
for live Timing and target calibration.

The September 20, 2026 sender additionally supports a trained CUDA meter
locator. It proposes the search region; fresh source pixels still supply the
full-bar top and white-fill measurements. Physical-input gating, APMG v1,
deadline handling and the installed slot-3 receiver are unchanged. Model
selection therefore requires restarting vision, not compiling or reinstalling
the Titan script. See the vision guide's trained-meter-locator section.

The September 12, 2026 sender update adds CUDA broad-search preprocessing while
keeping local geometry and motion fitting on CPU. It also predicts full-bar
contact for negative, zero and positive Timing. **APMG v1 and the installed GPC
receiver are unchanged**; this work does not require another slot-3 import.
The chosen baseline for calibrating this version is **0 ms**.

The receiver is exercised directly by a C++ harness with mocked GCV reads
(256 checks). On 2026-09-07 the official Gtuner IV 1.11.3.1 compiler also built
the prepared source successfully: **812 bytes**, with device auto-connect
disabled and the dedicated compiler process closed afterward. Evidence is in
`artifacts/green-meter/prepare.json` and `compile.json`; the reviewed artifact's
SHA-256 is `df18ac77418b4bd0d9e90cb73277789bc1bda15ce37a9375cf17be84b1553dee`.
The native carrier subsequently passed 14 direct diagnostic boundary cases
with Gtuner closed (`artifacts/titan-gcv-native/direct-identity.json`). The
official importer installed **Apollo Green Meter v1.00 into slot 3** and
verified unchanged slot 1/2 metadata (`artifacts/green-meter/program.json`).
A subsequent real USB capture confirmed that Titan's Square output released
during two physical holds and remained zero until the physical button was let
go. The measured input/output evidence is below; game timing and green-window
accuracy remain separate calibration work.

Installing into an already active slot leaves its previous program running
until the slot is reloaded. This was observed in the passive `0x11` report and
is documented by [ConsoleTuner](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agpc_scripting).
The stored slot 3 was reloaded through Gtuner's public slot-number button;
Apollo checks the reported active title/version/author before allowing output.

## Controller behavior

1. Start Apollo feedback while Square is released. The receiver adopts the
   sender's session only when the physical button is up.
2. Hold Square normally. Until the current meter is visible, the script leaves
   the physical button unchanged. At least one visible, unscheduled observation
   must arrive during this hold to arm its shot ID.
3. Apollo tracks the moving meter and determines a release time. Fresh updates
   can correct that deadline; the Titan counts down without a busy wait.
4. At the valid deadline, only Square is overridden to zero. It stays at zero
   until the physical Square button is released, then the next shot can begin.

The retained release in step 4 is deliberate: stopping CV after a completed
release must not turn a still-held physical button back into a new press. Before
release, lost meter, invalid feedback or expired heartbeat cancels the pending
action and leaves physical input alone. After release, those events preserve
the release latch until the user lets go. No timeout generates a press.

`get_actual()` reads the original input even after `set_val()` changes output.
The installed official `ps4.gph` maps `PS4_SQUARE` to `BUTTON_17`, the documented
Titan Two Square index. The script calls only `set_val(PS4_SQUARE, 0.0)` for
controller output. [Original input API](https://www.consoletuner.com/wiki/index.php?id=t2%3Aget_actual),
[output API](https://www.consoletuner.com/wiki/doku.php?id=t2%3Aset_val),
[Titan Two control map](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agpc_language_reference).

## APMG version 1: exactly 24 bytes

Every multibyte integer is unsigned and **big-endian**. This is an application
payload for the GCV buffer, not the native USB report envelope. The host must
send the exact 24-byte payload; the GPC GCV read API does not expose the received
payload length. The encoded length and checksum validate the expected message
shape. Neither is authentication.

| Offset | Size | Field | Validation |
|---|---:|---|---|
| 0 | 4 | Magic | ASCII `APMG`, `0x41504D47` |
| 4 | 1 | Version | `1` |
| 5 | 1 | Flags | Bit 0: meter visible; bit 1: release scheduled; all others zero |
| 6 | 2 | Length | `24` |
| 8 | 4 | Session | Nonzero; new session accepted only with physical Square up |
| 12 | 4 | Sequence | Nonzero and strictly increasing within the accepted session |
| 16 | 2 | Shot ID | Nonzero while visible; zero for neutral messages |
| 18 | 2 | Remaining delay, ms | `0..1000`; zero unless release is scheduled |
| 20 | 2 | Heartbeat lease, ms | `1..150`; sender default `75` |
| 22 | 2 | Checksum | Sum of bytes `0..21` |

Only three flag combinations are valid:

- `0`: neutral / no meter. Shot ID and remaining delay must both be zero.
- `1`: meter visible, no release scheduled. Shot ID is nonzero and delay is zero.
- `3`: meter visible, release scheduled. Shot ID is nonzero; delay may be zero.

Flag `2` is invalid: an unseen meter cannot request release. The checksum's
maximum possible sum is `22 * 255`, so it fits in 16 bits without wrapping.
`gcv_ready()` gates each read, and the typed `gcv_read(offset, &value)` API reads
multibyte data in big-endian order. Dynamic byte offsets use that pointer
overload; the direct scalar overload requires a compile-time offset.
[Update API](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agcv_ready),
[GCV read API](https://www.consoletuner.com/wiki/index.php?id=t2%3Agcv_read).

## Identity, cancellation and reacquisition

The sender creates a fresh nonzero session on worker start and sends neutral
heartbeats immediately. Sequence and shot ID do not wrap. Restart with a new
session while Square is up before either counter is exhausted. Sessions and
sequences prevent ordinary stale/repeated work from reusing an armed shot; they
are not cryptographic replay protection across historical sessions.

The detector increments the shot ID on each fresh meter acquisition. A visible
packet received while Square is up retires that shot: a meter already on screen
cannot arm a later button hold. Visible/unscheduled packets during a physical
hold arm a newer shot. Release packets can schedule only the same armed shot.

Retiring a shot means no later packet for that shot can arm or release it again
in the same session. Physical release, meter loss, malformed/repeated/old
feedback, heartbeat expiry or an incompatible shot/session retires the active
shot and cancels its deadline. Reacquisition must use a new shot ID and begin
with an unscheduled visible observation. A brief tracking failure can therefore
leave a shot fully manual; it must not reuse an uncertain deadline.

| Event | Before automatic release | After automatic release, still physically held |
|---|---|---|
| No feedback / stopped CV / PROG disconnected | Lease expires, pending deadline canceled; physical input continues | Keep Square released until physical release |
| Meter lost | Cancel immediately and retire active shot | Keep release latch |
| Visible unscheduled update, same armed shot | Cancel deadline, keep shot armed with fresh lease | Keep release latch |
| Malformed / repeated / older sequence | Cancel and retire active shot; do not refresh lease | Keep release latch |
| Different session while held | Cancel and reject session adoption | Keep release latch |
| New session while Square is up | Adopt session; reset its sequence and shot history | Physical release already cleared latch |
| Actual physical Square release | Cancel and retire active shot | Clear release latch |
| Release deadline and lease expiry on the same tick | Expiry wins; preserve physical input | Keep existing latch |

This table assumes the GPC script remains loaded and running. Removing power or
switching scripts resets Titan-side memory; no script can retain its latch
across those events without an independent device facility.

## Earlier and later timing

Python owns the signed timing setting and moving-meter prediction. In the
default `bar_top` mode, every timing sign uses the predicted arrival at the
measured inner top: negative means earlier, zero means estimated arrival, and
positive means later. When contact is observed, any positive wait is anchored
to contact rather than adding another frame's delay. The device never receives
a negative time: Apollo converts the selected target to a remaining
nonnegative delay.

The full-bar planner retains up to 24 observations over 160 ms, fitting the
latest 80 ms of normalized fill progress. A bounded acceleration fit can refine
the usual distance/speed estimate when at least five samples over 48 ms show
clear curvature. Before contact, countdowns begin within an 80 ms forecast
window. A future deadline can move in either direction as motion changes;
reversal, loss or a time-based stall check can cancel it. Once the deadline is
due, later estimates cannot undo an output the receiver may already have
released. These are sender decisions, not new wire fields.

Legacy `green_entry` is unchanged: nonnegative Timing waits for observed
contact, and negative Timing forecasts with the latest five observations,
adjusting an accepted future target only earlier.

The Python detector runs only during a fresh physical Square hold. Native input
assigns a generation to each observed rising edge before GUI/worker coalescing.
The frame records that generation and its observed press timestamp; active
feedback from a prior hold or a frame captured before the current press is
rejected. The native queue repeats the fresh-hold check before its first write.
This adds host gating without changing APMG v1 or the installed slot-3 receiver.
The device-side physical-button, session and lease checks remain required.

For a deadline expressed relative to the captured frame, the host subtracts
elapsed capture/processing/queue time before writing the packet. The host must
also reject stale frames and invalid intent before transmission; receiver TTL
starts when feedback arrives and cannot prove how old an image was before it
arrived. The pipeline retains only the latest intent and never queues a burst
of historical releases. Transport and capture latency remain calibration
limits even when processing takes about a millisecond.

Each new scheduled heartbeat contains the remaining delay to the same target
or a newly corrected target. It refreshes the lease and replaces the remaining
timer. The sender must not resend the original full delay on each heartbeat,
which would keep postponing release. A delay longer than the lease needs fresh
heartbeats throughout the wait. Neutral or visible/unscheduled feedback cancels
the scheduled timer. Expired work cannot be rescued by a same-shot late update.

The receiver uses saturating countdowns driven by `elapsed_time()`, documented
as milliseconds since the previous `main` iteration. It applies newly received
delays after accounting for that previous iteration, so a fresh delay never
loses time that passed before the packet arrived. Millisecond countdowns do not
guarantee millisecond image timestamps or end-to-end shot accuracy.
[Elapsed time API](https://www.consoletuner.com/wiki/index.php?id=t2%3Aelapsed_time).

Apollo's **Timing** control updates while CV and **Auto-release Square** remain
running. Python keeps an acquired meter's timing offset until the next cycle;
changing the control does not alter this shot's scheduled release or sender
session. Within that fixed offset, new motion observations can revise a pending
full-bar deadline earlier or later until due. Processing and target selection
require stopping vision; the **Auto / CPU / CUDA** choice changes image
computation only and leaves this feedback contract intact. The user reported
late shots with older predictors even at -90 ms, but those results do not
calibrate the new 0 ms baseline. Repeated real shots are still required; the
setting does not remove video/console latency.

## Physical input and Titan output verification

`artifacts/green-meter/live-feedback-wire-01.pcap` records two real user holds
with Apollo CV and native APMG delivery enabled. The read-only analysis in
`live-feedback-analysis.json` reassembled 6,000 kind-`0x13` input updates and
6,000 kind-`0x14` output updates over about 60 seconds. For both message kinds,
Square is zero-based control **16**, at payload byte offset **64**, decoded as a
signed big-endian 32-bit value divided by 65,536.

All times in this table are seconds from the capture's first packet:

| Hold | Physical input became 100 | First APMG release packet | First output sample at zero | Physical input returned to zero |
| --- | --- | --- | --- | --- |
| First | 53.848 | 54.511 | 54.529 | 56.378 |
| Second | 56.898 | 57.597 | 57.618 | 59.138 |

The first hold therefore retained a physically pressed input for about **1.850
seconds after Titan's output released**; the second did so for **1.519 seconds**.
There were 337 paired samples with physical input 100 and output zero, using
only input/output pairs within 5 ms. Output stayed released through each
remaining physical hold, as the receiver's latch requires.

The capture contains 3,596 APMG packets with valid checksums, no repeated or
decreasing device sequence, and no inter-packet gap exceeding the preceding
lease. Each tested hold had 16 visible/unscheduled packets before its first
release packet. Both first release packets carried 13 ms remaining after the
host adjusted the configured +20 ms target for source age. Output zero was
first observed about 18–21 ms later, consistent with that countdown and the
approximately 10 ms monitor sampling interval.

This verifies automatic release of **Square's reported Titan output**, while
the physical input remains held. It does not establish the exact actuation
instant, every other output control's behavior, HDMI capture latency, PS5 input
acceptance, or a successful green-window shot. Those claims need their own
measurements. The capture SHA-256 and full packet timeline are preserved in
the local analysis report; no controller input was synthesized by the analyzer.

## Source and validation boundaries

Keep `apollo_green_meter.gpc` and its relative `include` directory together for
drag-and-drop import. Its literal `METAINFO` title is **Apollo Green Meter**,
version **1.00**. Compilation additionally uses the installed official
`ps4.gph`; Apollo does not copy or redefine vendor compatibility headers.
Slot import should stage and hash these dependencies, compile with the official
compiler, and verify the target slot's reported title while preserving the
other slots. The receiver never selects a slot or changes device configuration.

[Receiver tests](../tests/unit/green_meter_receiver_tests.cpp) include the actual
GPC header and replace only the documented GCV reader. They cover timing,
expiry, arming, all malformed field categories, sequence and shot reuse,
reacquisition, physical-release races, completed-release recovery and counter
boundaries. Host compilation validates this state machine under C++ integer
semantics. The official GPC2 build and two-hold physical input/output
observation are recorded above. Broader game and timing behavior must not be
inferred solely from these state-machine tests or the two successful releases.
