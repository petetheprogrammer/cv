# Hardware inventory

Collected on 2026-09-07 using read-only Windows APIs. This records what the PC exposes at this moment, not every device connected downstream of the Titan Two or capture card. Apollo has not sent controller output or changed hardware configuration.

## Methods and retained evidence

- `tools/inventory-hardware.ps1` uses `Get-PnpDevice -PresentOnly` and cached `Get-PnpDeviceProperty` values, plus `Screen.AllScreens`. It produced **32** USB/HID/camera/monitor devnodes in `artifacts/hardware-inventory.json`.
- `src/devices/device_discovery.cpp`, exercised through `tools/hardware-probe.cpp`, uses SetupAPI and the documented HID descriptor APIs. Handles request zero desired access, with sharing; it does not read input reports, request feature reports, write reports, or open a video/audio stream. It produced **27** records in `artifacts/hid-descriptors.json`; the smaller count reflects HID collections plus selected parent classes instead of every USB HID parent devnode.
- `tools/usb-endpoint-probe.cpp` queries Windows hub connection metadata with `IOCTL_USB_GET_NODE_INFORMATION` and `IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX`, using zero-access handles. It produced **7** connected physical USB records with **0** query errors in `artifacts/usb-endpoints.json`. No raw USB control transfer, reset, descriptor request, or configuration request is constructed. These IOCTLs return the hub driver's device and open-pipe information. [Microsoft hub query reference](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/usbioctl/ni-usbioctl-ioctl_usb_get_node_connection_information_ex), [returned structure](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/usbioctl/ns-usbioctl-_usb_node_connection_information_ex)
- No serial numbers, unique device instance suffixes, device paths, EDID serials, private memory-slot names, audio/video frames, or controller input are retained in these files. Artifacts are local and excluded from Git.

## Primary devices directly observed

| Device | Identification and interface | Windows driver/status | Interpretation |
|---|---|---|---|
| Titan Two | USB/HID `2508:0032`, revision `0200`; HID product `Titan Two`, manufacturer `ConsoleTuner`; usage page `FFFF`, usage `0001` | USB parent service `HidUsb`; Microsoft `10.0.26100.9278`; PnP `OK` | Positively identified by independently read product/manufacturer and VID/PID. Vendor-defined HID is discoverable; its application payload is not specified by those identifiers. |
| Elgato 4K S | USB `0FD9:00AF`; video `MI_00`; audio `MI_02`; HID `MI_07`, usage page `FFA0`, usage `0001`; HID manufacturer `Elgato` | `usbvideo`, `usbaudio`, `HidUsb`, composite `usbccgp`; Microsoft `10.0.26100.9278`; PnP `OK` | Capture device is present. Enumeration alone does not verify the PlayStation feed, negotiated format, frame delivery, or passthrough. |
| Acer KA272 | Display identifier `ACR072C`, friendly name `Generic Monitor (KA272)` | `monitor`; Microsoft `10.0.26100.9278`; PnP `OK` | Windows exposes one primary desktop screen at `(0,0)`, **1920 x 1080**. |
| P5 General | No separate current USB/HID/PnP record or HID product name matches | Unavailable at the Windows discovery boundary | User reports it connected to Titan Two. Its manufacturer, VID/PID, downstream interfaces, and role cannot be independently identified from the Titan's PC-facing vendor HID descriptor. |
| Physical controller connected to Titan Two | No separate PC-facing gamepad identity found in this inventory | Unavailable at the Windows discovery boundary | The Titan's downstream input ports are not enumerated as a transparent Windows USB hub. No application-level Titan request was sent to inspect them. |

The official Titan Two guide independently lists normal product ID `2508:0032` and bootloader ID `2508:8032`. The observed device is the normal product; no bootloader interaction occurred. [ConsoleTuner device guide](https://www.consoletuner.com/wiki/doku.php?id=t2)

## HID report and endpoint metadata

| Device | HID input/output/feature report buffer lengths | Open USB endpoints returned by the Windows hub driver |
|---|---|---|
| Titan Two | **65 / 65 / 0 bytes** | `0x81` interrupt IN, maximum packet size 64, raw interval 1; `0x02` interrupt OUT, maximum packet size 64, raw interval 1 |
| Elgato 4K S vendor HID collection | **4097 / 4100 / 0 bytes** | Composite device currently reports `0x82` interrupt IN (64, interval 1); `0x87` interrupt IN (512, interval 1); `0x83` bulk IN (1024, interval 0) |

Report buffer lengths are Windows HID metadata, not a Titan protocol specification. Endpoint direction/type/packet size do not identify command semantics. Raw USB interval values are retained without translating them into an achieved application frequency. Open-pipe lists describe the currently selected configuration/alternate settings; they do not list every supported inactive capture endpoint or associate every endpoint with an interface. Endpoint zero is not part of the reported open-pipe list. No capture stream was started to change alternate settings.

## Other directly observed USB devices

| Product reported by Windows | VID:PID | Exposed organization |
|---|---|---|
| Gaming Mouse G402 | `046D:C07E` | Composite device; HID interfaces `00`, `01`; mouse, consumer/system controls, vendor collections |
| Corsair Gaming K55 RGB Keyboard | `1B1C:1B3D` | Composite device; HID interfaces `00`, `01`; keyboard/consumer/vendor collections |
| NZXT USB Device | `1E71:2007` | Vendor-defined HID |
| MYSTIC LIGHT | `1462:7C56` | HID |
| USB2.0 Hub | `05E3:0608` | USB hub, `USBHUB3` |

PC USB infrastructure includes two AMD USB 3.10 xHCI controllers and two USB 3.0 root-hub devnodes. No keyboard or mouse events were captured.

## Reference UI observations, separately attributed

During authorized Helios UI inspection, the reference application already displayed an active Titan bridge, firmware **1.12.3.1**, selected output **PlayStation 5**, `IN A`, `IN B`, and `OUT` cards labeled PlayStation 5, and `PROG` labeled Helios. Its device monitor displayed approximately **62-63 Hz**. These are reference UI reports, not independently measured Titan transport throughput or Apollo compatibility.

The reference Media Foundation capture selector displayed **Elgato 4K S**, with 1080p/60 FPS/YUY2 selected and Start unpressed. CV panels said video input was not detected. Existing bridge state was left unchanged. See `reference-capability-matrix.md` for observation context.

## Missing observations and next safe work

The user's two-monitor topology includes a gaming monitor through HDMI passthrough. Only one monitor is exposed to this Windows desktop. A downstream HDMI monitor may sit outside the PC display topology; that is an inference, not evidence of a missing or disconnected monitor.

The identity of P5 General, the actual controller model, console authentication, physical output behavior, capture formats supported by Media Foundation, and video delivery remain unverified. Preserve the current wiring. Continue simulated processing and capture-source enumeration independently. Obtain a documented Titan Two host interface before attempting protocol I/O; see `titan-integration.md`.

## Reproduce

From an Apollo checkout on Windows:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/inventory-hardware.ps1
g++ -std=c++20 -Wall -Wextra -Wpedantic -I src tools/hardware-probe.cpp src/devices/device_discovery.cpp -o artifacts/hardware-probe.exe -lsetupapi -lhid
./artifacts/hardware-probe.exe | Set-Content -Encoding UTF8 artifacts/hid-descriptors.json
g++ -std=c++20 -Wall -Wextra tools/usb-endpoint-probe.cpp -o artifacts/usb-endpoint-probe.exe -lsetupapi
./artifacts/usb-endpoint-probe.exe | Set-Content -Encoding UTF8 artifacts/usb-endpoints.json
```

Both native probes compiled and executed with the independently installed MinGW GCC **11.2.0**. JSON outputs parsed successfully with PowerShell `ConvertFrom-Json`. Windows HID discovery follows Microsoft's [finding/opening a collection](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/finding-and-opening-a-hid-collection) and [preparsed-data lifetime](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/obtaining-preparsed-data) documentation. Probes do not depend on Qt or reference-application binaries.
