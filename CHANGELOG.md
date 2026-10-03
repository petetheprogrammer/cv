# Changelog

Changes here describe source revisions, not published customer releases.
Earlier development history is retained in [STATUS.md](STATUS.md).

## Unreleased — 2026-10-03

- Reorganize the default workspace into compact Files, Scripts/Capture, Live
  view, Titan and Output areas. Script controls open automatically in a compact
  window. Existing layouts are backed up during the one-time migration; later
  customizations and control-window sizes persist.
- Simplify Auto Swing to everyday controls, with model setup and advanced tuning
  collapsed. Preserve saved tuning and hide inactive legacy timing controls.
- Make **Start vision** equip each built-in script's matching Titan receiver in
  slot 3, installing it only when required. Confirm the active receiver before
  starting vision, and support cancellation without terminating a flash writer.
- Keep the capture worker alive across a delayed Windows USB-handle release,
  allowing one watchdog interval for queued frames to arrive without extending
  stale controller-output validity.
- Document the required documentation/commit/push workflow and the proposed
  launcher update experience. The app updater is not implemented yet.

Validation: seven focused suites passed (`resource_library`, `titan_script_start`,
`cv_host`, `cv_window`, `titan_slot_window`, `desktop_smoke`, `layout_restart`).
The physical Titan test selected an already-installed receiver without writing,
then installed Fishing and restored Auto Swing in slot 3. Slots 1 and 2 remained
unchanged. See [startup behavior and verification](docs/script-startup.md).
The `swing_controls` and `workspace_layout` suites also passed for the compact UI.
