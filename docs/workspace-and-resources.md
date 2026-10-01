# Workspace and script resources

Apollo's main workspace has three columns: Scripts and Capture on the left,
Live view in the center, and Titan connection and Memory slots on the right.
Drag a panel title to move it. Open optional panels, including Controller,
Custom files and Output, from **Panels**. **Apollo → Reset layout** restores
the default arrangement.

## Choose a vision script

Click **Aim Engine**, **Auto Green**, **Auto Fishing**, or **Auto Swing** in Scripts. Your saved
model and tuning settings are retained. Choose **Custom script…** for your own
Apollo Python script; dropping a `.py` file also works.

Switching scripts unloads the previous vision script and disarms controller
output while leaving capture running. Click **Start vision** to run the new
script, then enable its controller action in **Script settings** when ready.
Changing the Python script does not program or activate a Titan memory slot.

## Preview sizing

**Fit** shows the complete frame at its original aspect ratio. Unused workspace
uses Apollo's background instead of black video padding. **Fill** fills the
preview area and crops the displayed edges where necessary. Both modes leave
capture resolution, detection input and controller calculations unchanged.

## Resources

The **Resources** navigation button opens the library inside Apollo. The first
catalog contains the four scripts bundled with the application; it requires
no account or server and does not claim to be an online marketplace.

- **Use script** equips the corresponding Python script.
- **Program slot N** programs the Titan's currently active slot. The number
  follows the Titan's reported active slot; selecting a different table row
  alone does not change it. Click the desired resource's button to compile,
  inspect, replace the current script, and verify the result. No file browser
  or second Program click is needed. The tooltip names the script being
  replaced. Apollo captures the displayed destination when you click and
  cancels if it observes a different active slot during preparation or the
  inspected contents no longer match. It never silently redirects the request.
- **Get GPC** saves a complete receiver bundle under **Downloads / Apollo
  Scripts**, including the `.gpc`, its required `include/` header, instructions
  and a file-hash manifest. Each download creates a new directory and preserves
  existing copies and edits.
- **Open folder** opens that exported bundle.
- Dragging the program button onto a specific memory-slot row remains an
  optional way to choose a different destination. Empty-slot drops install
  automatically; occupied-slot drops show a replacement review. Escape cancels
  the drag. **Browse GPC** remains available for custom source files.

Gtuner's installed compiler/programmer still runs behind Apollo during import.
Normal slot listing and activation use Apollo's direct Titan connection. Slots
4–9 require a microSD card; the import checks actual availability before writing.
If the three built-in slots are full, replace a selected slot or add microSD
storage. Replacement records the old slot metadata; it cannot back up the old
device bytecode, persistent configuration, or input translator. Keep the old
source files if you will need to reinstall that script. Apollo's bundled GPC
resources remain available in the library. Reinstalling the same reported
script/version is refused because a changed result cannot be verified by title.

There are no script-specific slot suggestions for the Resources program button:
it uses the active slot shown on the button. All four profiles recognize their
matching receiver in any active slot,
while checking its exact title, version and author. Only one receiver occupies
a slot at a time. Installation does not switch the active slot. Double-click
an installed receiver to activate it, then enable its Python controls as needed.

## Saved layouts

This refresh uses workspace schema 5. Older layouts retain the window geometry
and receive the new panel arrangement once. Previous geometry, schema and dock
state are retained in `workspace.ini` under `geometryBeforeRefresh`,
`schemaBeforeRefresh` and `layoutBeforeRefresh`. Later schema-5 layouts preserve
your panel positions and visibility normally.
