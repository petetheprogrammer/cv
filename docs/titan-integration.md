# Historical Gtuner helper research

**Retired 2026-10-01:** the helper and `--gtuner-helper` option are no longer part of Apollo's desktop or distribution. Monitoring, feedback, slot reads/activation and supported source compilation/installation are native Apollo paths. See [the current toolchain](titan-independent-toolchain.md), [monitoring](titan-two-usb-reference.md), and [GCV transport](titan-two-gcv-usb-reference.md). The sections below preserve earlier research, not current setup instructions.

Verified on **2026-09-07**: Apollo receives real normalized controller input and reported device output through a dedicated **Gtuner IV Python helper**. The first ten-second desktop evidence window recorded 85 displayed updates, a connected helper, a detected Titan Two, and non-neutral hardware input. This window includes startup and is not a USB polling-rate or latency benchmark. The evidence is [the local hardware report](../artifacts/titan-live/results.json); current acceptance results belong in [STATUS.md](../STATUS.md).

This optional helper route sends no physical controller output. Gtuner owns the hardware connection while an original Apollo adapter uses the vendor-hosted `gtuner.get_actual()` and `gtuner.get_val()` functions. The vendor publicly describes its Python interface as capable of reading controller input and usable for scripts beyond computer vision. [Vendor statement](https://github.com/J2Kbr/TitanTwo/issues/61#issuecomment-594069664)

## Implemented data path

```text
Titan Two PROG USB
    -> dedicated Gtuner IV
    -> Gpython running Apollo's original GCV adapter
    -> original, bounded Apollo JSON over a local named pipe
    -> Apollo receiver validation
    -> controller monitor
```

The existing console OUTPUT wiring need not be redirected to the PC. The supervisor uses Gtuner's public UI to select Apollo's adapter and **Null Video Input**. The null source supplies callback scheduling without capturing a camera. Each callback reads actual input and reported output, normalizes them, and returns `frame, None`, providing no GPC feedback. `get_val()` observation is not a write operation. Function documentation was checked within the user-approved vendor host; see [host research and setup](titan-host-research.md) for provenance and runtime details.

Gtuner and its Python runtime execute separately from Apollo. The desktop links Qt Core, Gui, Widgets, and Network; Network supplies the local pipe classes. Apollo loads no vendor DLL and does not link its synthetic controller runtime. External plugin manifests remain metadata only. The Gtuner compatibility environment is CPython 3.8.10, NumPy 1.19.5, and OpenCV 4.2.0.34 in `.deps`, not an enabled general-purpose Apollo plugin system.

## Public controller mapping

Apollo uses the PlayStation identities published in Gtuner's public `include/ps4.gph` and `include/ps5.gph` files. The mapping is explicit because generic controller names can assign different meanings to the same designator. The public headers accompany the [official vendor distribution](https://www.consoletuner.com/titan-two-downloads/).

| Apollo control | Gtuner designator |
|---|---|
| South / Cross; East / Circle | `BUTTON_16`; `BUTTON_15` |
| West / Square; North / Triangle | `BUTTON_17`; `BUTTON_14` |
| Left bumper / L1; right bumper / R1 | `BUTTON_7`; `BUTTON_4` |
| Back / Share / Create; Start / Options | `BUTTON_18`; `BUTTON_3` |
| Left stick click / L3; right stick click / R3 | `BUTTON_9`; `BUTTON_6` |
| D-pad up, down, left, right | `BUTTON_10`, `BUTTON_11`, `BUTTON_12`, `BUTTON_13` |
| Home / PS; touchpad click | `BUTTON_1`; `BUTTON_2` |
| Left stick X/Y; right stick X/Y | `STICK_2_X/Y`; `STICK_1_X/Y` |
| Left trigger / L2; right trigger / R2 | `BUTTON_8`; `BUTTON_5` |

Stick values are divided by 100 into [-1,1], with negative Y pointing up. Trigger values become [0,1]. Digital controls become bits in Apollo's 16-bit mask. Touchpad contact (`BUTTON_19`) is distinct from the touchpad click and is not mapped to that button. Touch coordinates, motion sensors, mute, and extra controls are outside the current normalized model.

## Connection, freshness, and recovery

Each connection opens a unique `apollo-titan-v1-*` local pipe with same-user access permissions. Apollo initially rejects all clients, then allows the Gpython process ID identified by its supervisor. Only one helper client is accepted. An already-running dedicated Gtuner is refused so a previous process cannot silently retain another session's environment. These are identity and lifecycle checks within one Windows account, not a sandbox for arbitrary Python code. [Qt local permissions](https://doc.qt.io/qt-6/qlocalserver.html#SocketOption-enum)

Frames have a four-byte little-endian length followed by an original JSON v1 object containing `version`, `sequence`, `timestampMs`, `connected`, `input`, and `output`. Each controller object contains `buttons`, `sticks`, and `triggers`. The receiver enforces a 4096-byte payload limit, an 8192-byte receive buffer and work budget, strictly increasing session sequences, the expected schema, and finite normalized ranges. The sender retains one pending sample and performs pipe writes outside the GCV callback.

Windows monotonic uptime timestamps prevent queued samples from becoming fresh merely because delivery was delayed. A packet at least 250 ms old or over 50 ms in the future is rejected. Accepted data expires against its sender timestamp; the receiver timer and status query both enforce that limit. Malformed data, stale data, pipe loss, and an explicit disconnect clear controller availability and normalized snapshots. The desktop shows dashes while data is unavailable and never substitutes generated results.

Gtuner can cache getter values after device loss. The supervisor therefore observes its public connection status approximately every 250 ms and writes an original timestamped status record. The adapter requires a positive record no older than 1250 ms before marking a device connected. This is an additional liveness gate with its own timeout: the 250 ms packet rule is not a complete physical-disconnect deadline. USB presence is independently refreshed by Windows PnP discovery, and the main controller display requires both presence and fresh helper data.

Disconnect first invalidates Apollo's data and closes the pipe, then requests supervisor/helper cleanup. Apollo starts disconnected on each launch. The helper has the current user's normal OS privileges; process separation does not restrict its filesystem or network capabilities. Security and dependency details are in [SECURITY.md](../SECURITY.md) and [third-party notices](../THIRD_PARTY_NOTICES.md).

## Historical direct-API research and physical output boundaries

This section records the earlier public-documentation investigation, not the current native feature set. Subsequent user-authorized USB captures supplied working native monitoring and GCV feedback contracts, implemented and measured in their separate references above.

The independently observed normal-mode Titan Two has VID/PID `2508:0032`, usage `FFFF:0001`, 65-byte HID report buffers, and 64-byte interrupt endpoints. Descriptors establish interface shape, not controller field offsets, request commands, framing, checksums, or ownership rules. The reviewed public sources did not supply a native Titan Two controller-stream contract; the later native implementation came from the authorized capture. The published `gcapi.h`/`gcdapi.dll` Device API describes **Titan One**, so it cannot be assumed to apply to Titan Two. [Vendor Device API](https://www.consoletuner.com/kbase/device_api.htm)

The optional helper callback path has not demonstrated low-latency controller forwarding. Desktop update counts do not measure USB latency, getter freshness, or end-to-end delay. The later direct route has its own captured and validated contract. A faster vendor-hosted sampler would still need a supported threading and update-cadence contract before its measurements could be interpreted as device samples.

The optional helper itself needs no private binary inspection, captured protocol traffic or guessed packet fields. It does not perform firmware updates, memory-slot writes, KMG capture, GPC feedback or physical output. Apollo's separate importer now programs reviewed slots through Gtuner, and the direct Green Meter path uses verified GCV feedback with explicit enablement and receiver expiry/latch rules. Live shooting calibration and console-path recovery remain separate acceptance work; a desktop disconnect action alone cannot promise physical neutralization after cable loss.

## Direct API and latency research addendum

A fresh public-source check on 2026-09-07 read all 15 comments in the vendor's native Device API request. The vendor discussed a planned API in 2017, then directed developers to its Gtuner-hosted Python interface in 2020. The thread contains no released Titan Two native SDK or controller report contract; its latest comment is dated May 2020. The public [TitanTwo repository](https://github.com/J2Kbr/TitanTwo) contains a README, and [GtunerIV](https://github.com/J2Kbr/GtunerIV) contains a README and the CV installer archive, rather than a native implementation. This establishes the scope of the available evidence, not that an unpublished or licensed interface cannot exist. [Device API discussion](https://github.com/J2Kbr/TitanTwo/issues/61#issuecomment-594069664)

The vendor changelog itself references a PROG interface API and a built-in Python module for input/output states. Helios also documents its own direct Titan bridge. Those facts show working vendor/application routes but publish no USB request or response schema for Apollo to implement. [Vendor changelog](https://www.consoletuner.com/titan-two-downloads/), [Helios bridge documentation](https://www.inputsense.com/products/helios/docs/plugins/output/titan-bridge/)

In 2018, the vendor stated that Device Monitor/Macro Recorder sampling was 10 ms and described USB bandwidth as a constraint. That is historical information about that monitor path, not a guaranteed current Python update rate or a limit on Titan's controller/console polling. No reviewed vendor source specified whether `get_actual()`/`get_val()` support another sampling thread or how often their cached values refresh. Calling getters more often therefore cannot by itself establish a higher rate of distinct device samples. [Vendor sampling explanation](https://github.com/J2Kbr/GtunerIV/issues/199#issuecomment-371622746)

The final local Apollo evidence recorded **12.0628 observed monitor updates per second**, with real non-neutral input and physical output disabled. This is a measured monitor update cadence through the current helper, not input-to-display latency, USB polling rate, or controller-to-console latency. The helper is an implemented monitoring route; low-latency forwarding remains separate work. [Final hardware evidence](../artifacts/titan-final/results.json)

The subsequent automated Connect/Disconnect/Reconnect/Close check passed with changing physical stick values and no surviving owned helper processes. Its initial observed UI cadence was lower, **4.9765 Hz**, so the earlier 12 Hz observation is not a promised rate. [Lifecycle evidence](../artifacts/titan-lifecycle-complete/lifecycle-results.json)
