# Xbox through Titan Two — preview

The local desktop provides Xbox control labels, a setup guide and shared Titan MLB
timing for PlayStation and Xbox. It uses the existing native Titan PROG transport and
unchanged receiver programs. **On October 16, 2026, the owner confirmed that Xbox
works with Apollo through the Titan Two setup.** This is a user-reported hardware
result; the exact Xbox model, controller, firmware and Apollo version were not
provided. The report establishes that the tested setup works, without asserting
that every script, button, timing configuration or recovery case was tested.
Xbox Remote Play is not implemented and is a separate future transport.

## Setup

1. In Gtuner IV, select the output protocol matching the console: **USB Xbox
   Series X|S** or **USB Xbox One**. Close Gtuner before Apollo opens Titan PROG.
   Apollo's console selector does not write device configuration or firmware.
2. Connect the console's official Xbox controller to Titan **INPUT-B** for
   authentication, Titan **OUTPUT** to the console, and Titan **PROG** to the PC.
   Verify ordinary controller operation on the console before testing automation.
3. In Apollo's **Connection** panel, select **Xbox**, then **Titan Two**, and
   choose the capture card. Start
   vision connects Titan, prepares the matching receiver in slot 1 and selects it.
   Receiver installation does not enable automatic output.
4. Auto Swing uses Xbox button labels from the Connection panel. The equipped Retro model
   uses the same automatic calibration and saved Titan timing as PlayStation.
   Enable Auto Swing deliberately for practice pitches and tune the timing if
   needed. Shared settings do not establish identical measured console latency.

The vendor documents the Xbox Series protocol and controller-authentication wiring
in its [Xbox Series setup guide](https://www.consoletuner.com/wiki/doku.php?id=t2:usage_guides:systems:xboxseries).
Its [Xbox One guide](https://www.consoletuner.com/wiki/doku.php?id=t2:usage_guides:systems:xboxone)
documents the corresponding Xbox One protocol and authentication controller.
Actual compatibility must be tested with the console/controller firmware in use.
The same steps are available inside **Tools > Xbox / Titan setup**.

## Buttons and receiver compatibility

| PlayStation | Xbox | Titan designator |
|---|---|---|
| Cross | A | BUTTON_16 |
| Circle | B | BUTTON_15 |
| Square | X | BUTTON_17 |
| Triangle | Y | BUTTON_14 |
| L2 / R2 | LT / RT | BUTTON_8 / BUTTON_5 |
| Options | Menu | BUTTON_3 |
| Touchpad click | View | BUTTON_2 |

These are the vendor's [GPC control positions](https://www.consoletuner.com/wiki/doku.php?id=t2:gpc_language_reference).
Apollo keeps its existing wire slots, saved aim-binding IDs and receiver command
IDs. Xbox **View** is labeled on the touch-click slot, not the separate PlayStation
Create/Share slot. Additional Xbox Share/Elite paddle support is not claimed.

The controller monitor and generic controls show paired labels. MLB's button-label
selector shows A/X/B for its three existing swing choices. The default swing is A;
**RT + D-pad Left** toggles swing/PCI, **RT + D-pad Right** adjusts the pitch box,
and physical **B** cancels automatic swing/PCI. Stale-input, disconnect, license,
receiver-identity and expiry checks remain unchanged. Neither selecting Xbox nor
signing in enables output.

## Calibration compatibility

PlayStation and Xbox now share `swing/titan/calibrations`, keyed by detector hash
and swing button. Switching button labels preserves the selected button, equipped
calibration and timing adjustment. It still disarms output, invalidates held
shortcuts and changes the revision before another swing can be scheduled. Label
selection neither detects the console nor configures Titan's output protocol.

The first load migrates valid saved references into the shared registry as each
model/button is used. The formerly selected console has priority when both legacy
registries contain matching measurements; that preference is saved once, so later
label changes cannot switch profiles. The other legacy registry supplies missing
references. A saved entry for the selected button (including its tuned baseline)
precedes borrowing another button's timing. Without one, matching-button
measurements precede another button's baseline. New shared entries take precedence
on later loads. Old PlayStation and
Xbox settings remain intact for recovery. Missing or damaged equipped-default
copies recover using the existing matching-model fallback without arming output.

Existing `apollo.swing-contact/1` files retain their original bytes and measurement
metadata. A recognized `console` value (`playstation` or `xbox`) describes where a
Titan reference was measured; it no longer blocks the other console. The timing
tooltip identifies a reference measured on the other console. This does not claim
Xbox gameplay verification or change the reviewed pitch measurements.

PS5 Remote Play remains separate under `swing/remotePlay`. Its adjustments never
overwrite Titan tuning, and explicitly Remote Play-tagged references cannot load
into Titan. Remote Play still rejects Xbox-tagged references. Detector hash,
capture mode, reviewed samples, swing button and script-license checks remain in
place. The existing Titan Retro default is +27 ms; Remote Play starts at +40 ms.
Model choice, capture settings, boxes and PCI tuning remain shared and must be
checked after changing consoles. Model accuracy and physical delay cannot be
inferred from matching buttons.

## Validation and remaining acceptance

The shared-timing change has focused regression coverage for label changes,
per-button tuning, all three legacy registry formats, conflict precedence,
restart, provenance, Remote Play separation and unchanged licensing gates.
Synthetic Xbox GPC mapping tests remain in `native_protocol_tests.cpp`; existing
real-report fixtures remain PlayStation-derived. No hardware writes, output test,
backend change or CI run is part of this local change. The native engine and
receiver/package identities are unchanged. Local validation results are recorded
in the changelog; the staged change is not a published customer update.

The October 16 owner report supersedes the earlier lack of a working Xbox test.
Detailed acceptance results for sustained passthrough, all input labels
(especially View), stale/disconnect cancellation, license expiry and measured
practice-pitch timing have not been supplied.
