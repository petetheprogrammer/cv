# Apollo roadmap

Apollo 0.4 combines direct Titan Two monitoring, modern Python computer vision, verified native GCV feedback and a GPC2 compiler/slot-import workflow in one dockable workspace. Panels can move, resize and stack as tabs, with saved arrangements. Apollo Green Meter is installed and active in Titan slot 3; live automatic-release accuracy and timing calibration remain unconfirmed. Simulation is retained only in development tests and benchmarks; the desktop has no simulated input or output route.

| Phase | Acceptance criteria | State |
|---|---|---|
| 0: Reference and environment | Independent build; hardware inventory; capability matrix; clean-room evidence | Complete for the initial milestone |
| 1: Desktop | Clear connection controls, controller view, movable plugin panels, persisted layout | One window with four movable panels, tabbed/nested docking, guarded closure and schema-3 layout persistence |
| 2: Controller engine | Bounded processing, deterministic transformations, neutral faults, profiles and editable graphs | Partial: core and bounded linear graph tested; profiles, graph UI and general DAG remain |
| 3: Titan bridge | Documented transport, real normalized monitoring, expiry, disconnect/reconnect, physical output with explicit enable | Direct HID monitoring and GCV carrier verified; active Green Meter receiver confirmed; explicitly enabled Square-release route implemented, with live timing and recovery validation pending |
| 3a: GPC2 import | Real compilation, deliberate target selection, preserved other slots, reported device verification | Empty-slot import and explicit reviewed replacement verified in slot 3 with slots 1/2 preserved; normal desktop drops remain empty-only; restorable device backups remain unavailable |
| 4: Capture | Selectable capture device, requested formats/FPS, live preview, timing and recovery | Real DirectShow/OpenCV capture implemented; Elgato 4K S verified at 1920 x 1080 and approximately 60 results/s |
| 5: Plugins | Python 3.11+/native workers, bounded IPC, lifecycle and eventual enforced capabilities | Apollo CV API and supervised trusted-local Python worker implemented, tested on 3.12.10; no untrusted-code sandbox; catalog remains metadata only; native DLL workers pending |
| 6: ACL | Original language/compiler/VM, bounded execution, timers, diagnostics and fault neutrality | C++ state foundation only |
| 7: Profiles and distribution | Migrations, recovery, saved run groups, complete licensing, clean-machine installer | Geometry and CV settings persist; local runnable bundle and pinned CV setup available; general profiles and installer remain |

## Current completed work

- Independent C++20/Qt 6 application and local build/deployment scripts.
- One dockable workspace for Titan input, Computer Vision, Titan memory slots and Diagnostics; optional details remain hidden initially.
- Read-only Windows device discovery and documented Gtuner `get_actual` / `get_val` integration.
- User-authorized USB protocol observation, capture-derived native decoder and direct HID input without Gtuner.
- Local named pipe restricted to the current user and expected Gtuner worker process; bounded frame validation and stale-data clearing.
- PlayStation control mapping based on the vendor's public input headers.
- Dedicated vendor helper setup with Null Video Input, no camera or GPC feedback.
- Independent Apollo CV API with read-only BGR frames, immutable settings, optional preview and at most 255 bytes of feedback. General feedback stays local; explicitly enabled Green Meter messages use a validated 24-byte APMG route. Python 3.11+ is supported, with a tested CPython 3.12.10/NumPy/OpenCV environment.
- Supervised CV process, latest-frame/result buffering, 250 ms result and independent preview expiry, bounded logs/IPC and descendant cleanup. Trusted local scripts keep normal user access to files, network and subprocesses; process isolation is not a security sandbox.
- Real Elgato 4K S capture at 1920 x 1080 and approximately 60 results/s, including actual desktop preview and stop/restart evidence. Generated unit-test pixels are not used as live hardware evidence.
- Source/dependency staging, hash-pinned Gtuner compilation and actual installation of the original receive-only diagnostic into empty Titan slot 3. Its reported title was verified and slot 1/2 fingerprints remained unchanged.
- Native GCV carrier verified with 42 captured diagnostic payloads/acknowledgements and all 14 boundary lengths acknowledged through direct Windows HID with Gtuner closed. Startup, framing and limits are preserved in the [GCV USB reference](docs/titan-two-gcv-usb-reference.md).
- Explicit replacement of our slot 3 probe with `Apollo Green Meter v1.00`, preserving slot 1/2 fingerprints and original receipts. Fresh runtime metadata confirmed the new script active in slot 3 while direct input ran at **98.26 Hz**: `artifacts/green-meter/program.json` and `native-reloaded.json`. This confirms installation/activation, not shooting accuracy.
- Moving-meter detection, **-150 to +250 ms** timing adjustment, default-off output enablement and the paired Square-only GPC receiver. Source-age expiry, a one-item native feedback queue and the physical-release latch limit stale/repeated actions; actual console-path recovery checks remain separate.
- All **17 CTest suites** passed in the current Windows build (`build/test-results.xml`). Software fixtures and actual-device evidence remain separate in [STATUS.md](STATUS.md).

## Next executable work

The direct-connect requirement is implemented for native monitoring on Titan Two firmware 1.12.3.1, with approximately 98 valid input updates/s in the first live checks. The capture-derived protocol and remaining compatibility limits are documented in [native protocol evidence](docs/titan-native-protocol.md). The legacy GCV reader remains an optional fallback. The initial 0.2 monitoring milestone performed no firmware, slot or physical-output writes; separately authorized 0.3 work now includes actual GPC2 slot installation through Gtuner's public programming UI.

Direct CV feedback and the paired Green Meter receiver are implemented. Python runs in Apollo's modern worker; Gtuner is used for compilation/programming and was used for the completed protocol observation. The next acceptance milestone is reliable, explicitly enabled Square release on live shots, following the [Green Meter guide](docs/green-meter.md), [receiver contract](docs/apollo-green-meter.md) and [Apollo CV API](docs/apollo-cv-api.md). Live timing calibration is in progress; current user observations do not yet establish automatic-release accuracy. Restarting CV clears **Auto-release Square**, so it must be explicitly re-enabled before evaluating that behavior.

1. Calibrate the moving-meter detector on ordinary and fading shots. Record whether Square was held continuously until Apollo released it, the explicit output-enable state, timing offset, detections and observed console result. Verify early and late settings separately; still images and transport acknowledgements cannot determine a successful shot offset.
2. Validate the current Square-only receiver on the existing console chain: sustained passthrough, actual release timing, lost meter, stale capture, worker/process exit, PROG cable loss and deliberate rearming. Before release, expired feedback must cancel the pending action; after release, the latch must prevent a new press until physical Square is let go.
3. Extend import coverage with one real table-row drop through all desktop stages when an empty target is available. Explicit occupied-slot replacement now checks the existing title/fingerprint and archives metadata; add a verified bytecode/configuration backup and restoration workflow before claiming rollback support. Slots 1–3 are internal; 4–9 remain unavailable on the current device without microSD. [Importer contract](tools/gtuner/README-import.md).
4. Add versioned profiles, reusable script modules, bounded output patches, deterministic ownership and an explicit output lifecycle. Keep capture, processing, receiver delivery and controller clocks separate. Reuse tested transforms without connecting the development simulation runtime to hardware.
5. Generalize beyond the explicitly enabled Green Meter contract only with defined per-control ownership, versioned messages and tested recovery behavior. Measure capture, detector work, native delivery and console latency separately; retain the current default-off policy.

Keep input, preview, locally staged feedback, submitted output and verified receiver status distinct. Capture rates, native monitor rates, GCV acknowledgements and active-slot metadata do not establish live shooting accuracy or a camera-to-console latency measurement. The native carrier, active Green Meter receiver and script lifecycle are implemented; gameplay calibration and console-path recovery remain acceptance work. Broader untrusted-plugin containment, per-project dependency management, general profiles and native compiler/programming interoperability remain separate engineering work.
