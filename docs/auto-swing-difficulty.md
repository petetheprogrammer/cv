# Auto Swing difficulty presets (local, unpublished)

The **Batting difficulty** selector offers All-Star, Hall of Fame and Legend.
Match the batting difficulty selected in MLB The Show 26. Apollo does not change
the game setting, infer rank, or automatically follow Dynamic Difficulty.

Changing level immediately disarms output, cancels the pending swing through the
existing controls/router path and sends a new settings revision. Re-enable only
after confirming the selected level. The model, 4% detector confidence, 350 ms
default button hold, PCI ranges, license and receiver protocol are unchanged.

## What the preset changes

These are **provisional Apollo tolerance presets**, based on the owner's supplied
relative estimates. They are not measured or officially verified Good/Perfect
windows for MLB 26:

| Preset | Relative tolerance | Fit timing uncertainty | Contact estimate spread | Queued estimate drift | Maximum late allowance |
| --- | ---: | ---: | ---: | ---: | ---: |
| All-Star | 100% | 30 ms | 25 ms | 65 ms | 17 ms |
| Hall of Fame | 83.5% | 25.05 ms | 20.875 ms | 54.275 ms | 14.195 ms |
| Legend | 67% | 20.1 ms | 16.75 ms | 43.55 ms | 11.39 ms |

A smaller configured late allowance is also scaled; zero remains zero. Harder
presets can skip a pitch whose tracking is too uncertain or whose deadline has
already passed. All-Star preserves the existing algorithm's baseline bounds.
The limits are internal, not extra sliders. Unknown native difficulty identifiers
are rejected; missing legacy settings use All-Star. Corrupt saved UI selections
fall back to All-Star with output off.

## Pitch speed and calibration

Apollo fits the observed ball movement and apparent radius using actual capture
timestamps. The swing deadline remains **measured contact time + that level's
fine adjustment - calibrated command-to-contact delay**. We do not replace that
with 21/17/15-frame countdowns or subtract a fixed 90-100 ms for Legend. A smaller
timing window does not establish a new button-to-contact delay. Release-to-mitt
time also describes a different endpoint from the calibrated contact plane.

The owner supplied illustrative 100 MPH flight ranges of 21-22, 17-18 and 15-16
frames at 60 FPS. Those ranges and the exact 16.5%/33% reductions were not
independently verified in official MLB 26 documentation. The implementation uses
their relative tolerance scales provisionally and uses synthetic trajectories
at the range midpoints for regression coverage, not as game-validation evidence.

The official controls reference describes timing and contact location without
providing those numerical windows:
https://mlb26.manual.theshow.com/en/controls-hitting.html

Fine adjustments are saved per **model + swing button + transport + difficulty**.
Existing timing becomes the All-Star baseline unchanged; the first visit to a
harder level starts from that baseline until tuned. HOF edits do not become the
starting value for Legend. PS5/Xbox through Titan retain their shared Titan
calibration; Remote Play keeps a separate registry. Restarts restore the level
and adjustment without arming. No old calibration or model file is rewritten.

The saved per-level adjustments are tuning values, not new measured calibration
certificates. Test each level in practice with a consistent pitcher, camera,
capture and transport. If the existing calibrated command delay or acquisition
time is too long for a fast pitch, Apollo may skip it; the preset does not bypass
freshness, tracking or licensing checks to force a late swing.

## Verification and rollout

`mlb_difficulty` tests actual native trajectories at all three synthetic speeds
under every preset, correct deadlines, one action per pitch, stricter rejection
of an uncertain fit, legacy defaults and invalid setting types. Existing native
parity and swing tests protect baseline behavior. Controls tests cover old
profiles, separate tuning, transport/button changes, revision/disarm behavior,
restart and retained fixed confidence/hold.

The new policy header is part of the native implementation hash. A new signed
Auto Swing descriptor and its exact host registration are required for licensed
live testing, alongside the staged Pinpoint changes. The local practice setup
below completed that registration; no GitHub Actions or customer publication
was performed. Live difficulty acceptance remains outstanding.

Focused development validation: commit `41a7f01` passed 378 native synthetic
trajectory/policy checks. Commit `ec4c894` passed the complete Swing controls
test executable, including the new independent-profile coverage. Both were
compiled locally with the previously verified Qt/MinGW toolchain; generated
calibration/model resource bytes were unchanged. Integrated desktop run
`261026060303-0dfe43` at clean commit `f6e2b6a` then passed its build and all 18
selected CTests, with zero skipped: native difficulty/MLB, controls, Pinpoint,
paid runtime/licensing, controller start/output, CV window, desktop smoke and
layout restart coverage. These development checks do not replace full release
verification or physical game acceptance.

## Local practice preview - October 26, 2026

Run `261026175450-05bcc7` at `609a8c6` passed its build and all 19 selected CTests.
The exact tested executables are staged separately under
`%LOCALAPPDATA%\ApolloPracticePreviews\Difficulty-609a8c6`, with the desktop
shortcut **Apollo Difficulty Preview**. The existing customer install remains
unchanged. The preview still displays version 0.4.9; it is an unpublished build,
not a new public installer. Existing settings/calibrations were backed up locally
before launch. All embedded Python source hashes match the passed source, all
three native packages match their compiled implementations, and the separate
bundle smoke test passed with hardware disabled.

Signed Auto Swing descriptor `native-practice-20261026.1` is 501 bytes, SHA-256
`23e403b2ebdfbe55ef283399327e06dd3f23d338a06efb048b3ed09b065dc8fa`.
It was registered on the unchanged backend after a protected backup, independent
restore verification, isolated SQL/idempotence rehearsal and the deployed
backend's signature check. The transaction added only its release/audit records;
existing rows, entitlements, agent state and service process IDs were preserved.
No public feed/package upload, license grant, schema change or backend rollout
was performed. Local evidence is in `artifacts/difficulty-preview/` (ignored).

For practice, sign in with the existing licensed account if prompted, connect
the selected output device, and open Auto Swing controls. Choose **Batting
difficulty** to match MLB 26, then start MLB vision. Use the same batter, pitcher,
pitch type, camera and location for five pitches on each level; record early,
good/perfect, late and skipped pitches separately. Changing difficulty disarms
Auto Swing, so re-enable it deliberately after each switch. Start with the saved
timing, then tune only **Calibrated timing adjustment** for that level if needed.
The preview was left without capture or automatic output running. On initial
inspection it required sign-in and was looking for the Titan Two PROG connection.
