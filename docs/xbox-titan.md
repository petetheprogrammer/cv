# Xbox through Titan Two — preview

The local desktop provides Xbox control labels, a setup guide and a separate MLB
timing-calibration registry. It uses the existing native Titan PROG transport and
unchanged receiver programs. **No Xbox is available on PROX: console authentication,
real Xbox monitor reports, output and gameplay timing remain unverified.**
This is preview preparation, not a claim of customer-ready Xbox compatibility.
Xbox Remote Play is not implemented and is a separate future transport.

## Setup

1. In Gtuner IV, select the output protocol matching the console: **USB Xbox
   Series X|S** or **USB Xbox One**. Close Gtuner before Apollo opens Titan PROG.
   Apollo's console selector does not write device configuration or firmware.
2. Connect the console's official Xbox controller to Titan **INPUT-B** for
   authentication, Titan **OUTPUT** to the console, and Titan **PROG** to the PC.
   Verify ordinary controller operation on the console before testing automation.
3. Select the capture card in Apollo. Use the normal matching-receiver/start-vision
   workflow; receiver installation does not enable automatic output.
4. Open **Auto Swing > General > Console > Xbox via Titan (preview)**. Import
   reviewed timing measured on this console, model, camera and capture mode.
   Enable Auto Swing deliberately only when ready for a practice-pitch test.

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

The controller monitor and generic controls show paired labels. MLB's console
selector shows A/X/B for its three existing swing choices. The default swing is A;
**RT + D-pad Left** toggles swing/PCI, **RT + D-pad Right** adjusts the pitch box,
and physical **B** cancels automatic swing/PCI. Stale-input, disconnect, license,
receiver-identity and expiry checks remain unchanged. Neither selecting Xbox nor
signing in enables output.

## Calibration compatibility

PlayStation retains its original `swing/calibrations` registry and legacy fallback.
Xbox uses `swing/xbox/calibrations`, with its own selected swing button and calibrated
timing adjustment. Switching consoles disarms output, invalidates held shortcuts
and changes the revision before another swing can be scheduled. Returning to a
console restores its saved timing without arming. An empty Xbox registry cannot
borrow PlayStation timing automatically.

Existing `apollo.swing-contact/1` files remain readable. If a file explicitly
contains `console`, it must match `playstation` or `xbox` as selected. Legacy files
without that field can still be imported explicitly; the user must know which
console produced the measurements. Model choice, capture settings, boxes and PCI
tuning remain shared and must be checked after changing consoles. Cross-platform
model accuracy and capture/command delay cannot be inferred from matching buttons.

## Validation and remaining acceptance

The local desktop build and eight focused CTest suites pass: swing controls,
native protocol, CV window, workspace layout, swing receiver, aim receiver,
fishing receiver and fishing controls. These cover disarming on console changes,
separate calibration restoration, Xbox labels and shared GPC control positions.
Tests use temporary settings and synthetic Xbox GPC frames; existing real-report fixtures remain
PlayStation-derived. No firmware/configuration write, output test, backend change,
push or GitHub CI is part of this work. The native engine/package is unchanged.
The tested executable is installed in the current local bundle; Apollo was
closed normally and reopened using the same settings directory.

When Xbox hardware is available, verify authentication and sustained passthrough,
all input labels (especially View), receiver output, stale/disconnect cancellation,
license expiry and practice-pitch timing before promoting preview support.
