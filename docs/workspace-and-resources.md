# Workspace and script resources

Apollo's default workspace has four columns: Files with Controller beneath it
in the bottom-left corner, Scripts and Capture, Live view, and the connection
panel with Memory slots for Titan. Output spans the bottom of the three working
columns beside Controller. Controller inputs stay visible alongside Live view.
Drag a panel title to move it, or reopen a closed panel from **Panels**.
**Apollo → Reset layout** restores this arrangement.

The bottom-left Controller default is staged locally as of October 11, 2026.
It applies to new profiles and Reset layout; existing schema-6 saved layouts
keep their positions and sizes. No settings migration or server registration
is required for the layout change itself. The installed app remains unchanged;
this shares the local staging branch with the pending MLB controls update.
The Release build, `workspace_layout`, `workspace_layout_native`, and staged
desktop smoke/restart passed. The rendered default workspace was visually
checked; these checks did not connect hardware or start controller output.

**Output → Connection** omits the received-sequence counter for Titan and the
equivalent physical-report sequence for Remote Play. Internal sequence tracking
and hardware diagnostic reports are unchanged. This display cleanup is staged
locally with the workspace changes. The Release build and staged desktop smoke
passed; no physical connection was started for this display-only change.

### Controller refresh

The monitor keeps each report's sequence and timestamp, including when the
displayed controls are unchanged. The analog diagram redraws on availability,
stick or trigger changes. Button and source labels update independently.
Disconnects and invalid input clear both displays. The Connection report
is formatted on the next refresh while its tab is visible, using only
the selected transport. The default Event log tab needs no report formatting.

No saved layout or controller settings change. The local offscreen
`workspace_layout` fixture checks repeated neutral reports, analog changes,
button sources, invalid data, disconnects and tab visibility. It uses
synthetic reports without connecting a controller.

## Internal tools withheld for now

Dataset Studio (including annotation, training, model history and pitch batches)
is not available in normal/customer Apollo builds. There are no navigation,
Tools, View/Panels or dock-context-menu entries for it. Old saved layouts cannot
recreate it, and `--show-datasets` fails before opening settings. It is never
constructed; annotation/training jobs do not start and `annotation.ini` and
`training.ini` remain untouched. Existing datasets, trained models and script settings
are retained. Selecting an existing model in a script's settings still works.

The source and isolated tests remain for development. To enable Dataset Studio in a
private build, configure with `-DCMAKE_BUILD_TYPE=Debug -DAPOLLO_INTERNAL_TOOLS=ON`.
This option defaults OFF and is rejected for non-Debug configurations. It is
independent of `APOLLO_DEVELOPMENT` and does **not** enable a licensing bypass.
Reset it to OFF before returning to the normal `windows-local` build preset.
There is no customer setting, environment variable or runtime flag to enable it.

NetX is included in customer Beta 0.4.13 under **Tools → NetX network timing**.
It starts idle even if a saved layout opens its panel. Monitoring and calibrated
timing following require explicit actions; neither auto-starts on app launch.
See [NetX network timing](netx-network-timing.md) for calibration and limits.

Customer installs exclude the tools' C++ implementations and the `aim/` training
and `annotation/` helper folders. Packaging requires `internalTools: false` in
`distribution-policy.json` and rejects stale helper folders or `network_probe.exe`.
`tools/build.ps1 -Deploy` preserves the previous bundle and creates a clean new
one. It does not delete private source, user datasets or standalone older copies.
This is a distribution/availability choice, not DRM for previously shared code.

Regression coverage includes a real old layout with visible tool docks, reset
and restart, all menu routes, real-executable CLI rejection (including attempted
environment overrides), untouched tool settings, build-policy checks and stale
bundle rejection. Run `tools/build.ps1 -Deploy -MaxBuildJobs 2` and
`.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/verification/python`.
These tests use isolated settings; they do not start capture, probe the network,
program a Titan or generate controller input.

Local verification on October 5, 2026 (baseline `f94bc42`, clean working tree):

- Before edits: seven affected CTest targets passed.
- Final: `cmake --build --preset windows-local --parallel 2` and
  `ctest --test-dir build --output-on-failure --parallel 2 --output-junit hide-tools-final-ctest.xml`
  succeeded: **58 passed, 0 failed**. This includes five real-executable/build-policy
  cases in `internal_tools_boundary` and the saved-layout/menu regression checks.
- Python: `./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/hide-tools/python`
  returned **719 passed, 0 failed, 3 unchanged skips** (optional captured-frame
  fixtures absent). These skips are not hardware acceptance passes.
- An isolated Debug build with internal tools ON and licensing development mode
  OFF compiled successfully with two jobs. Its smoke passed with both tools
  present; the clean customer bundle's smoke passed with both tools absent.
- Both distribution guards passed on the clean candidate at
  `artifacts/hide-tools/customer-bundle`. Smoke evidence is in
  `artifacts/hide-tools/{bundle-smoke,internal-debug-smoke}/results.json`.
  The customer screenshot was inspected. No capture or physical output was started.
- An initial new test used Qt's 800x800 offscreen display, which clamped the
  existing 1400x850 geometry assertion. It now uses the same native display as
  the existing desktop smoke test; the unchanged assertion passes.

Reports are local; GitHub CI and live hardware acceptance were not run for this
change. The staged bundle does not replace an open Apollo process. Close the
desktop application before updating the normal `dist/Apollo` installation.

## Choose a vision script

Click **Aim Engine**, **Auto Green**, or **Auto Swing** in **Scripts**. Your saved
model and tuning settings are retained. Choose **Custom script...** or drop a
`.py` file to use your own Apollo Python script. See
[Minecraft auto-fishing](apollo-fishing.md) for the legacy fishing setup.

Switching scripts unloads the previous vision script and disarms controller
output while leaving capture running. Click **Start vision** to run the new
script, then enable its controller action in **Script settings** when ready.
Changing the Python script does not program or activate a Titan memory slot.

## Roblox Auto X Clicker

Select **Roblox** in **Scripts** to open **Auto X Clicker**. Choose the console
and controller route under **Connection**.

- **Titan Two** requires an active **Apollo Universal v1.00** receiver. Select
  **PS5** for Cross or **Xbox** for X.
- **PS5 Remote Play** sends Cross through a connected PS5 session with a
  DualSense attached to Apollo's PC by USB.

The clicker needs live input from the connected controller. Stop vision and any
Assisted Pitching output before you start. You can leave capture off. Open
Roblox on the console, set **Time between presses** to 100–5,000 ms
(250 ms by default), and choose **Start**. Apollo remembers the interval.

Open **Controller** to see live **Output buttons** alongside physical presses.
The clicker counts taps observed in the Titan Two device monitor or in
controller reports sent through Remote Play. The count resets each time you
choose **Start**. Remote Play reports the state sent to the PS5.

Choose **Stop** or close the panel to stop pressing the button. The presses
reach the connected console, including its menus, so stop the clicker before
leaving Roblox. If the controller disconnects or you change the controller
route or active Titan slot, choose **Start** again to resume.

## Script controls appearance

Auto Swing, Aim Engine, Auto Green and legacy Minecraft fishing share a dark
theme with violet accents. Section cards group related options, status messages
have a colored border, and enabled output checkboxes use a green highlight.
Disabled controls remain visibly muted. Smaller windows scroll their contents
while keeping the start/stop and Done buttons available.

The theme lives in `src/app/script_controls_style.h`; small checkbox and arrow
images are embedded from `assets/controls/`. This presentation change preserves
saved settings, calibration and control behavior and requires no migration.
The October 9, 2026 validation covered the `cv_window`, `swing_controls` and
`fishing_controls` CTest suites. Set `APOLLO_MENU_SCREENSHOT` to a PNG path in an
existing directory when running `cv_window` on Windows to render isolated
previews of the vision panels, Swing's four pages and compact dialog sizes. The
October 9 review inspected the previews with capture and controller output
idle.

## Preview sizing

**Fit** shows the complete frame at its original aspect ratio. Unused workspace
uses Apollo's background instead of black video padding. **Fill** fills the
preview area and crops the displayed edges where necessary. Both modes leave
capture resolution, detection input and controller calculations unchanged.

## Resources

The **Resources** navigation button opens the local catalog for Aim Engine,
Auto Green, and Auto Swing. You can browse these resources without an account
or a server connection. Open the Roblox panel from **Scripts**.

- **Use script** equips the corresponding Python script.
- **Program slot N** programs the Titan's currently active slot. The number
  follows the Titan's reported active slot; selecting a different table row
  alone does not change it. Click the desired resource's button to verify embedded bytecode,
  inspect, replace the current script, and verify the result. No file browser
  or second Program click is needed. The tooltip names the script being
  replaced. Apollo captures the displayed destination when you click and
  cancels if it observes a different active slot during preparation or the
  inspected contents no longer match. It never silently redirects the request.
- Bundled controller source is no longer exported. The compiled receivers are
  embedded in the desktop/native installer; resource drags carry only an ID.
  No `.gpc`, `.gph`, assembly listing, or standalone `.gbc` is extracted.
- Dragging the program button onto a specific memory-slot row remains an
  optional way to choose a different destination. Empty-slot drops install
  automatically; occupied-slot drops show a replacement review. Escape cancels
  the drag. **Browse GPC** remains available for custom source files.

Apollo uses its independent compiler for custom source and its native installer
for both custom and embedded controllers; Gtuner is not required. Direct
programming supports only internal slots 1–3 on firmware 1.12.3.1. SD-slot
programming and translators remain unsupported. Replacement records the old slot
metadata; it cannot back up old device bytecode or persistent configuration.
Keep your original custom source if you will need to reinstall it. Embedded
receivers remain available in the library. Reinstalling the same reported
script/version is refused because a changed result cannot be verified by title.

There are no script-specific slot suggestions for the Resources program button:
it uses the active slot shown on the button. The vision profiles recognize their
matching receiver in any active slot,
while checking its exact title, version and author. Only one receiver occupies
a slot at a time. Replacing the active receiver through Resources reloads that slot after verification.
Other installations do not select a new active slot. Enable automation separately.
See [controller source protection](controller-source-protection.md) for limits.

## Saved layouts

This refresh uses workspace schema 5. Older layouts retain the window geometry
and receive the new panel arrangement once. Previous geometry, schema and dock
state are retained in `workspace.ini` under `geometryBeforeRefresh`,
`schemaBeforeRefresh` and `layoutBeforeRefresh`. Later schema-5 layouts preserve
your panel positions and visibility normally.
