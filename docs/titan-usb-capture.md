# Read-only Titan USB capture investigation

The user explicitly authorized device-scoped USB traffic capture and protocol inference, superseding the earlier restriction on inspecting traffic. This investigation remains limited to interoperability: no firmware changes, memory-slot writes, controller-output injection, or authentication changes. The resulting default Apollo bridge now reads HID directly; see [native protocol evidence](titan-native-protocol.md). The offline analyzer itself never opens or writes a USB device.

Wireshark 4.6.8 and USBPcap 1.5.4.0 were installed from their official distributions on 2026-09-07. Following the user's restart, the USBPcap driver is running. Windows hub metadata and the USBPcap attached-device topology identify the Titan at USBPcap1, device address 2 for this session. Recheck this mapping before subsequent captures. [Original installation evidence](../artifacts/titan-usb-setup/setup-results.json)

## Capture scope and provenance

After restart, identify the Titan's actual USBPcap root-hub capture interface, bus number, and current device address. Windows port/hub location and VID/PID are not the USB device address; addresses can change after reconnecting. Confirm identity before capture and filter USBPcap to that device. Do not enable capture of every device or newly attached devices.

These commands enumerate capture interfaces and their attached-device selections without starting capture:

```powershell
& 'C:\Program Files\USBPcap\USBPcapCMD.exe' --extcap-interfaces
& 'C:\Program Files\USBPcap\USBPcapCMD.exe' --extcap-interface '\\.\USBPcapN' --extcap-config
```

Actual capture requires administrator privileges. Stop its console with Ctrl+C or `q`; redirected stdin is not a reliable substitute for the console key. Do not use the utility's alternative that restarts all USB devices to avoid a Windows reboot.

For a bounded unattended development capture, `tools/usbpcap-bounded-capture.cpp` is an original small client of USBPcap's published driver API. It accepts an explicitly verified interface number, one address (1–127), duration (1–600 seconds), and a new output path. It uses overlapped reads, disables all/new-device capture, does not inject descriptors, and stops filtering and closes its handles on completion. Creating `<output>.stop` also stops it. It writes a separate status file and never sends a command to the captured USB device. Three discarded launcher smoke checks exposed unreliable console stopping; the replacement driver-API utility passed a five-second idle start/stop check and the full actual capture with graceful stop.

```powershell
& ./.deps/Qt/Tools/mingw1310_64/bin/g++.exe -std=c++20 -O2 -municode -static tools/usbpcap-bounded-capture.cpp -o artifacts/usbpcap-bounded-capture.exe
# In an elevated shell, with the mapping rechecked first:
& ./artifacts/usbpcap-bounded-capture.exe 1 2 60 'C:\path\to\new-capture.pcap'
```

The capture command has this shape, with the interface and address replaced by the verified values:

```powershell
& 'C:\Program Files\USBPcap\USBPcapCMD.exe' -d '\\.\USBPcapN' --devices 'DEVICE_ADDRESS' -s 65535 -o 'artifacts\titan-usb\unique-session.pcap'
```

Use a new output filename for each session. Omit `--inject-descriptors`: that option inserts synthesized setup records and would mix generated metadata with the traffic being investigated. Keep captures short, retain the original file, and record the tool versions, verified selection, active host application, and user-observed action/timing separately. Record rest, a deliberate Cross press/release, and a deliberate right-stick movement in separate captures or well-marked intervals. Other host applications should not compete for the device during a controlled session.

USB captures can contain device descriptors and other data outside the selected report stream. Keep the files local. The analyzer ignores nonmatching devices after reading their fixed USBPcap metadata and never exports the IRP pointer, absolute timestamps, or whole payloads. Byte values are a separate explicit option.

## Offline analysis

`tools/analyze-titan-capture.py` uses only Python's standard library and opens only the specified file. Both `--bus` and `--device` are mandatory. Start with a metadata summary. The following bus/device numbers and endpoint are illustrative, not observed Titan addresses or an established report format:

```powershell
python tools/analyze-titan-capture.py artifacts/titan-usb/rest.pcap --bus 1 --device 3 --label rest
python tools/analyze-titan-capture.py artifacts/titan-usb/cross.pcap --bus 1 --device 3 --endpoint 0x81 --transfer interrupt --phase completion --byte-stats --show-values --label cross
```

Replace the selection with verified capture metadata. Additional filters are `--direction in|out`, `--payload-length N`, `--start-seconds S`, and `--end-seconds S`. Endpoint direction and request/completion phase are independent: an IN request is not an IN completion. Times are relative to the first record matching bus and device, before the other filters. Start is inclusive and end is exclusive; the capture clock is not a hardware-latency measurement.

JSON output groups records by endpoint, direction, transfer type, phase, URB function, completion status, control stage, header length, and declared/captured payload lengths. `--byte-stats` adds a distinct-value count and transition count for each byte offset, comparing successive complete selected payloads in the same group. `--show-values` additionally includes the observed hexadecimal values. These statistics do not establish button identities, signedness, scaling, command meanings, or a usable native connection. Repeated controlled observations and independent validation are required before any protocol inference becomes an implementation contract. Every report has `source_verified: false` because a file parser cannot certify physical provenance; a label is supplied by the caller.

## Supported framing and limits

The parser accepts classic PCAP 2.4 with USBPcap linktype **249**, both byte orders, and microsecond or nanosecond timestamps. PCAPNG must first be exported as classic PCAP retaining USBPcap encapsulation. USBPcap's packed 27-byte base header is always little endian. Header length determines payload placement; control-stage metadata is checked, while isochronous extension contents and all transfer payloads remain opaque. This is an original implementation of the [official USBPcap capture format](https://desowin.org/usbpcap/captureformat.html), informed by the [PCAP format draft](https://www.ietf.org/archive/id/draft-gharris-opsawg-pcap-02.html).

Default limits are 512 MiB per file, 1 MiB per captured/original record, one million records, 256 selected groups, and 4096 bytes per complete payload when byte statistics are requested. Reads are bounded and unselected payloads are discarded in chunks. Exceeding a limit or encountering malformed framing fails with an error instead of returning a partial report. A legitimate capture-truncated payload is counted and flagged but excluded from byte statistics; a truncated file or USB header is rejected. The supported subset requires each target record's original length to equal its USBPcap header length plus declared data length and rejects reserved info bits. No undocumented transfer fields are guessed.

Run the fixture suite with:

```powershell
python tests/unit/usb_capture_tests.py
```

The offline analyzer tests use generated **parser fixtures**. They validate framing, selection, resource bounds, and neutral statistics; they are never hardware evidence. Actual device traffic was subsequently captured in `artifacts/titan-usb/gtuner-controls-01.pcap` and independently validated by native hardware reads. The separate native decoder tests include four hardware-derived input payloads with capture provenance, plus explicitly generated error cases.
