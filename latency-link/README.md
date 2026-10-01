# LinkPilot 0.1

A standalone Windows console-link and latency utility. Start `LinkPilot.exe` normally; it needs no sign-in, packet driver, or administrator access for monitoring.

## Before connecting the console

Select your ASIX USB Ethernet adapter. Start measurement to compare your PC-to-router latency with a configurable IPv4 reference target (default `1.1.1.1`). These are ICMP round-trip measurements from the PC, **not console-to-game-server latency**. A missing reply is not proof that game traffic was lost. Some devices limit ICMP responses. The graph and statistics use the most recent 120 probes; jitter means the mean absolute difference between consecutive successful probes. Timeouts break that sequence. Zero-millisecond replies are retained as valid results at Windows' measurement resolution.

The console link displays its physical connection and IP status independently. A green cable link alone does not prove Internet sharing is configured. Internet sharing, routing, firewall settings, DNS, MTU, packet contents, and game traffic are not modified by the app.

## Connect the console

1. Keep the PC's normal Ethernet connection attached to the router.
2. Connect the console's Ethernet port to the USB adapter with a separate Ethernet cable.
3. With the console powered on, confirm LinkPilot reports a cable link.
4. Configure Windows Internet Connection Sharing separately if the console must access the Internet through the PC. The Network Connections button opens Windows' adapter list. Sharing can change the USB adapter's IP configuration; record existing settings first. We have not enabled or validated sharing on this PC.
5. Run the console's own network test and use its in-game latency display to judge actual gameplay. This first version does not measure the console's encrypted game protocol or transparently accelerate it.

## Optional ASIX profile

The Apply button previews the exact settings and requests administrator approval. It supports only the ASIX AX88179 USB adapter and refuses to modify an adapter with a default route. It disables Energy-Efficient Ethernet and Selective Suspend and sets Interrupt Moderation Rate to Low. This is an experiment to reduce potential local delays, not a guaranteed reduction in Internet ping. Lower moderation may increase CPU work and turning off energy-saving features increases power use. Checksum offloads, firewall, speed/duplex, and all other adapter settings stay as they are.

The helper saves the original values under `%LOCALAPPDATA%\LinkPilot` before changes and briefly restarts only the selected USB adapter. Restore recovers those original values. The settings persist after closing the app, so use Restore to undo the profile. Partial apply failures trigger rollback; a failed rollback keeps the backup available. A preexisting backup is never overwritten. Do before/after measurements with the same console, game, server, and workload; PC reference pings do not traverse the downstream USB link and cannot validate this profile's benefit to the console.

For busy household connections, router-side queue management may matter more than an adapter setting. This app does not shape other devices' traffic or claim to eliminate server processing or distance-related latency.

## Build and verify

Run `powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\build.ps1 -Test`. Uses the installed .NET Framework C# compiler; no package download is required. `dist\LinkPilot.exe --probe-test` runs a short live PC-path probe and writes `probe-test.json`. `--screenshot` renders the app's initial state into `preview.png` without capturing other applications.

The Apply/Restore helper also provides read-only inspection: `powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\adapter-profile.ps1 -Action Inspect -AdapterId <GUID>`. This does not change adapter settings. Apply/Restore can disconnect the console link briefly and should be used outside an active session.

## Technical references

- [Microsoft: network adapter performance tradeoffs](https://learn.microsoft.com/en-us/windows-hardware/drivers/network/performance-in-network-adapters)
- [Microsoft: Ping status and APIs](https://learn.microsoft.com/en-us/dotnet/api/system.net.networkinformation.ping?view=netframework-4.8.1)
- [Microsoft: Set-NetAdapterAdvancedProperty](https://learn.microsoft.com/en-us/powershell/module/netadapter/set-netadapteradvancedproperty)
