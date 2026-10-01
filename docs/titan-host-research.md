# Titan Two host research and verified adapter boundary

Research and local validation: **2026-09-07**. This addendum supersedes the earlier uncertainty in [titan-integration.md](titan-integration.md) about a usable controller return path. A supported **Gtuner IV hosted Python interface** exists and was used successfully to read the user's connected Titan Two. This is distinct from a standalone USB SDK.

## Primary-source contract

The Titan Two developer's [Device API issue #61](https://github.com/J2Kbr/TitanTwo/issues/61) remains an open request for a standalone API. It contains 15 comments; the GitHub HTML view did not display them during this review. GitHub's public issue-comments API supplied the complete discussion. On March 3, 2020, the developer explicitly described Python controller input and GPC communication in version 1.07 and stated the Python host could support purposes beyond computer vision. This is the direct basis for Apollo's original adapter. [Developer statement](https://github.com/J2Kbr/TitanTwo/issues/61#issuecomment-594069664)

The [official downloads changelog](https://www.consoletuner.com/titan-two-downloads/) describes Gtuner's built-in `gtuner` module for input, output, LED, and force-feedback state, and a null video source. The listed Windows release is Gtuner IV 1.11. The developer's later [GCV example](https://github.com/J2Kbr/GtunerIV/issues/406#issuecomment-797575167) establishes the `GCVWorker(width, height)` / `process(frame)` lifecycle and a return pair whose second entry is feedback. Apollo returns `None` for that entry.

The vendor's [computer vision forum link](https://www.consoletuner.com/forum/viewtopic.php?f=2&t=14717) and [wiki page](https://www.consoletuner.com/wiki/doku.php?id=t2:gtuner_iv:computer_vision) returned access errors during this review. No restriction was bypassed. The official [Gtuner repository](https://github.com/J2Kbr/GtunerIV) includes `install-cv.zip`; its public batch file specifies OpenCV Python 4.2.0.34 and optional PyWin32. The repository is a vendor issue tracker, not a licensed standalone Titan USB implementation.

## API observed through its supported host

An original small GCV script used ordinary Python `dir()` and callable docstrings while running in official Gtuner. No binary inspection, private module extraction, USB traffic analysis, or private reference-app code was used. Local metadata was saved to ignored research artifacts.

| Public entrypoint | Observed meaning |
|---|---|
| `gtuner.get_actual(identifier)` | Controller input value, returned as a float percentage. |
| `gtuner.get_val(identifier)` | Controller output value as observed by Gtuner; this function reads it. |
| `gtuner.led_get(identifier)` | LED status reader. |
| `gtuner.ffb_get(identifier)` | Force-feedback status reader. |
| `gtuner.gpc_string()` | GPC string reader. Apollo does not need it. |

The module has no public connection, port identity, sample sequence, device timestamp, or sample-age getter. Its getters must not independently establish live connection. During a deliberate disconnect using Gtuner's public Device Selector, the GCV worker remained active and retained cached values. The status bar's `Titan Two (version)` indication disappeared. Apollo therefore combines a fresh, bounded local status heartbeat from that public UI with Windows device presence and expiry of adapter samples.

The verified constants are `BUTTON_N = N-1` for 1 through 21; right stick X/Y are `STICK_1_X/Y` (21/22), left stick X/Y are `STICK_2_X/Y` (23/24), and paddles are 38 through 41. Apollo uses symbolic constants. The vendor-distributed `include/ps5.gph` maps Cross/Circle/Square/Triangle to buttons 16/15/17/14, touchpad click to button 2, Create to button 18, and touch contacts to buttons 19/20. A touch contact is different from a click. The current adapter's button labels follow this PlayStation mapping; other controller layouts need an explicit mapping choice.

## Local verification and limits

The official helper connected to the already plugged Titan Two and displayed firmware **1.12.3.1**. Existing controller, console, and PROG wiring was retained. A null-source GCV probe read nonzero stick values from the real device and observed values through both read APIs. Its observed callback cadence was approximately **13 Hz** on this configuration. This is a host callback rate, not a USB polling rate or a measured end-to-end latency. The later Apollo end-to-end run and counters are recorded in [STATUS.md](../STATUS.md).

The bridge does not send transformed controller state, load a GPC program, alter slots, flash firmware, or change authentication/output protocol. Console output continues under the device's existing configuration. Gtuner's output reader can show that existing state; it does not prove Apollo can drive it. The public `gcv_ready()` / `gcv_read()` feedback route remains a separate potential future output implementation with device-side fail-safe work. [GCV feedback documentation](https://www.consoletuner.com/wiki/doku.php?id=t2:gcv_ready)

## Reproducible isolated host setup

Run `powershell -NoProfile -ExecutionPolicy Bypass -File tools/setup-gtuner.ps1` from the repository. The script downloads and checks fixed SHA-256 hashes for the official vendor ZIP, CPython 3.8.10 embedded Windows archive, NumPy 1.19.5 wheel, and OpenCV Python 4.2.0.34 wheel. It installs only under `.deps` and checks imports. [CPython release and embedded package](https://www.python.org/downloads/release/python-3810/), [NumPy release metadata](https://pypi.org/pypi/numpy/1.19.5/json), [OpenCV release metadata](https://pypi.org/pypi/opencv-python/4.2.0.34/json)

Gtuner's helper embeds Python using a standard layout: expand `python38.zip` into `Lib`, install the wheels under `Lib/site-packages`, and place official native `.pyd` files and their companion non-Python DLLs in `DLLs`. A valid standalone `python.exe` import check alone does not establish that Gpython can import those modules. Missing native-module dependencies caused a host error until this layout was completed. The tested combination uses NumPy 1.19.5; a trial with a newer NumPy did not establish a working host configuration.

The launcher sets process-local `PYTHONHOME`, `PYTHONPATH`, and `APOLLO_ADAPTER_DIR`; it prepends the isolated Python directory to only that process's PATH. In the dedicated helper's plain-text `Gtuner.cfg`, `ComputerVision/python_path` must contain the full `python38.dll` path. `FileExplorer/working_dir` must identify the adapter directory because the GCV list scans that directory even when a `.py` file is opened by command line. `ComputerVision/video_input=0` is verified as the null video source, and the launcher explicitly selects it again.

Gtuner GUI automation uses exposed Windows UI Automation controls. Qt5 combo entries require their Invoke action; SelectionItem alone can leave the real action unchanged. Before starting GCV, the launcher explicitly activates the Computer Vision tab through its public Invoke action and verifies the selected tab. Opening a Python file by command line can otherwise leave the editor selected. The launcher emits the actual child **Gpython** process ID for the named-pipe client check. It hides the helper after startup, refreshes only a boolean public connection status, and accepts `stop` on stdin to stop the Apollo GCV worker. The source script needs a PowerShell `begin` block so redirected stdin does not defer its body until pipeline input arrives.

The supervisor creates a Windows job with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` before launching Gtuner. It rejects a preexisting helper rather than adopting unknown script/session state. The supervisor owns the job's only handle, so normal exit and a forced supervisor termination also terminate its Gtuner/Gpython descendants. Graceful stop and abrupt supervisor-kill tests both left no helper processes. A hard kill can leave the last heartbeat file unchanged; receiver process ownership and heartbeat expiry must therefore continue to gate live state. [Microsoft job-object lifecycle](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects)

The isolated Python/OpenCV versions are legacy compatibility dependencies. CPython's release page states that 3.8 is unsupported. Apollo does not redistribute Gtuner's proprietary binaries in its application bundle or claim rights to reuse its protocol. Gtuner itself may load its own Online Resources page; the Apollo adapter has no network, camera, or audio acquisition code. This distinction is relevant to product wording.
