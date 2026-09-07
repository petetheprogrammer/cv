# Security and recovery

Apollo is intended for accessibility, controller customization, diagnostics, capture, research, testing and legitimate automation. It has no telemetry, account system, update service or network code in this milestone. Camera/audio capture and physical controller output are not implemented. Development dependency downloads are explicit build-tool operations.

Only original compiled-in simulation executes. External plugin manifests are metadata: validation neither loads an entrypoint nor grants any capability. Network is therefore inactive for every plugin in this build. Future execution must enforce requested permissions with an OS containment/broker design; JSON declarations and a separate Python process alone do not enforce a network/filesystem sandbox. Native plugin crash containment also requires a process boundary.

The controller thread handles no untrusted executable code, device I/O or logging. It uses bounded state/graph/queue storage. Malformed controller values and disconnect produce neutral simulated controls. Stop All Output takes effect on the next worker tick; output always starts disabled after process restart. Software-only stop cannot guarantee physical neutral output after cable loss, OS failure or application death; a verified device-side watchdog is a prerequisite for later physical routing.

Device discovery uses Windows PnP and zero-access HID descriptor handles. It does not capture keyboard/mouse events, request feature/input reports, write output reports or modify device configuration. Retained inventory excludes device serials and unique instance paths. Session logs contain Apollo events and validation messages; they remain local. Logs rotate at startup above 1 MiB, and the on-screen event buffer retains 400 lines. Diagnostic export/redaction is not implemented; do not describe current raw local logs as a safe export feature.

Qt's platform/image/style plugins are independent Qt dependencies. Apollo's manifest catalog is a separate system and never scans Helios directories. Clean-room constraints are recorded in `docs/clean-room-notes.md`. No private binaries, protected formats, proprietary schemas, reference visual assets or authentication information belong in Apollo.

Safe-mode startup, third-party process limits, capability grants, profile migrations, signed installers and full recovery are future acceptance gates in ROADMAP.md. No external report, message, account, purchase or publication has been made for this project.
