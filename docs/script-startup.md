# Built-in script startup and Titan slot 1

Originally developed 2026-10-03; integrated with current licensing and embedded
controllers on 2026-10-09. The local preview switches the automatic destination
to slot 1 on 2026-10-11. This behavior applies when an authorized **Start vision**
starts a bundled script. Start capture remains a separate action. The commercial
native-engine gate still applies before any receiver preparation; this does not
enable unfinished commercial execution or bypass the licensed MLB menu.

## User workflow

1. Start capture and choose Aim Engine, Auto Green, Auto Fishing or Auto Swing.
2. Press **Start vision**. Apollo connects Titan if needed and reads a fresh slot
   directory. The button shows preparation progress while capture stays open.
3. Apollo equips the matching receiver in **slot 1**. A different or outdated
   script there is replaced using Apollo's embedded receiver and native programmer.
4. The authorized controls window opens when Start vision is pressed. Vision
   starts after Titan confirms the running receiver. Enable the output toggle
   once the existing execution and availability checks permit it.

Slot 1 is shared between these scripts. Its current contents can be replaced;
Apollo shows this next to Start vision. Switching scripts through this workflow
replaces its previous receiver; the embedded receivers remain available to install
again. Slots 2 and 3 are not targeted. No Gtuner, USBPcap or administrator prompt
is needed for normal startup.

| Script | Bundled receiver | Version |
| --- | --- | --- |
| Aim Engine | Apollo Aim Engine | 1.04 |
| Auto Green | Apollo Green Meter | 1.00 |
| Auto Fishing | Apollo Fishing | 1.00 |
| Auto Swing | Apollo Auto Swing | 1.04 |

If the title/version and Apollo author already match, Apollo selects slot 1 without rewriting
flash. If that receiver is already active in slot 1, no reload is needed.
Pairing uses the canonical bundled Python path; an unrelated custom script with
the same filename cannot trigger an automatic receiver installation. Custom
Python without a known pairing starts without this Titan setup step.

## Installation, failure and cancellation

`TitanScriptStart` coordinates connection, fresh directory inspection,
installation, reconnection and runtime confirmation. `TitanSlotsWindow` retains
the native import flow's exclusive USB ownership and exact replacement checks:
verify embedded bytecode, inspect the device, bind the target's old
title/fingerprint and artifact hashes, write slot 1, and verify reported metadata.
The coordinator reloads the receiver after replacement and waits for actual
runtime identity, not merely a USB write acknowledgement.

**Stop vision**, stopping capture, selecting another script, or closing the
workspace cancels pending startup. Authorization is checked before preparation
and before each later receiver operation; loss of authorization cancels startup. Cancellation prevents later import stages;
an already-running writer finishes and releases USB ownership before monitoring
resumes. Cancellation never starts vision afterward. Programming failures,
unsupported slot contents, disconnects and unconfirmed activation leave vision
off with an explanation. The coordinator never retries a flash write itself.

Connection/directory/activation stages have 10-second deadlines; the programming
chain has a 120-second startup deadline. Its expiry cancels future stages and
waits for any in-flight writer rather than killing it. An occupied slot with an
input translator remains subject to the existing native installer's rejection.

## Capture during the USB handoff

On the development PC, releasing the Windows PROG handle delayed the GUI thread
by about 1.15 seconds. The old one-second capture watchdog could run before
queued worker output was drained, fault capture and cancel an otherwise valid
installation. The watchdog now detects a delayed timer turn and allows its next
100 ms interval to service queued output. A genuinely stalled worker still
faults. The existing 250 ms result/feedback expiry remains unchanged; this does
not make stale results usable or make the blocking USB close instantaneous.

## Verification

Offline checks cover matching/outdated/empty slots, runtime identity, compile
and activation failure, timeout, script changes, and cancellation before and
during programming. GUI checks confirm that pending startup keeps capture alive,
that Stop cannot be undone by a late completion, and that script/capture changes
cancel setup. Worker tests reproduce the GUI pause with both live and stalled
workers. Resource tests compare catalog titles/versions with embedded receiver metadata.

```powershell
cmake --build --preset windows-local --parallel 2 --target Apollo titan_script_start_tests titan_slot_window_tests cv_host_tests cv_window_tests resource_library_tests
ctest --preset windows-local -R '^(titan_script_start|titan_slot_window|cv_host|cv_window|resource_library|desktop_smoke|layout_restart)$' --output-on-failure
```

### Slot-1 change (October 11, local preview)

The coordinator and installer share one fixed startup destination. Older
receivers in slot 3 stay there; they do not satisfy a slot-1 startup. No slot is
erased or migrated simply by updating Apollo. With Titan selected, starting a
bundled script connects once, inspects slot 1, installs if necessary, activates
it and waits for matching runtime metadata. Remote Play uses its PC receiver
and never enters this programming path.

The local Release build and four targeted suites (`titan_script_start`,
`titan_slot_window`, `cv_window`, `licensing`) passed. Coordinator/importer
regressions cover the new destination, old slot-3
receivers, a disconnected start through installation and activation, and
existing cancellation and failure behavior. Physical slot-1 installation has
not been performed for this change. Historical slot-3 evidence below stays
labeled with its actual destination. A candidate executable also passed the
disconnected startup smoke and bundle-distribution checks using separate test
settings. The tested executable was installed into the isolated preview after
the main application exited. The previous executable was backed up; the preview
settings and normal owner executable were verified unchanged. No GitHub CI or
push was requested.

### Historical physical-device check (October 3, before integration)

All seven suites passed at that earlier revision. That installed owner build was exercised on the attached
Titan: Auto Swing startup produced no import operations; Fishing then compiled,
installed and became active in slot 3; Auto Swing v1.04 was restored by the same
Start vision action. Capture/vision ran afterward, with output toggles off.
Slots 1 (Creative GPC v1.00) and 2 (Apollo Aim Engine v1.04) were unchanged.
This verifies slot metadata/runtime identity, not byte-for-byte flash readback
or gameplay accuracy. Local receipts are under `artifacts/slot3-startup-20261003/`
and are deliberately excluded from Git.

The October 9 integration adds isolated authorization-before-preparation and
revocation-during-preparation regressions. It has not been installed on a physical
Titan or the working owner bundle as part of this merge.

See [the native compiler/programmer reference](titan-independent-toolchain.md)
and [workspace controls](../README.md#arrange-the-workspace).
