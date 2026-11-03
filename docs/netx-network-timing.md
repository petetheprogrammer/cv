# NetX network timing

Availability: included from customer Beta 0.4.13. Dataset Studio remains
excluded from customer builds. NetX adds interface traffic rates, local meter
pipeline visibility and explicit controls to apply calibrated timing.
Opening the tool does not start monitoring
or enable automatic adjustment. No packet contents are captured, redirected or
modified, and it never sends controller output or grants a script license.
Open **Tools → NetX network timing**. The panel docks inside the main window;
View also lists it, and its placement is saved with the workspace.

## Local design refresh (not yet published)

The refreshed panel separates **Overview**, **Network** and **Timing**. Its
teal-accented styling is scoped to NetX. Overview shows compact RTT, variation
and unanswered-probe cards, a 60-second RTT graph, a connection-state badge and
local meter readings. Network contains the destination, adapter, traffic and
export controls. Timing contains the saved-shot profile, calibration and the
existing opt-in apply/follow controls. Changing tabs never starts monitoring or
enables timing following. Tabs scroll vertically in narrow docks.

The graph plots real ICMP replies at their recorded timestamps. Missing replies,
invalid values, reversed clocks and sampling gaps over 2.5 seconds break its
line. No samples, or only unanswered requests, show an empty state rather than
zero latency. Stopped recordings are labelled; values leave the graph after
60 seconds. The renderer updates at the existing twice-per-second UI interval,
with no extra probe worker, chart dependency or hot-path capture work.

This is a local preview of a later update; public 0.4.13 retains its earlier
panel layout. Monitoring, calibration, the 25 ms follow bound and licensing
behavior are unchanged.

Windows offscreen layout fixtures explicitly load Apollo's Segoe UI font and
control icons into their own test process. This avoids replacement-square font
metrics; no system font or display setting is changed. Narrow-dock checks cover
all three tabs at 330 px, alongside the unchanged apply/follow behavior fixtures.

## What is measured

Enter one IPv4 destination and select **Start monitoring**. The default,
`1.1.1.1`, is a general internet check. A router address can isolate the local
network. Every second, a background thread sends one 32-byte ICMP echo request,
with a 750 ms timeout. No administrative driver, traffic interception, packet
modification, or network-setting change is involved. Opening Apollo does not
start probes. Stop, closing the panel, and application shutdown stop monitoring.
Switching to another dock tab leaves an explicitly started monitor running.

The last 60 samples are kept in memory and **Export recent measurements** writes
their destination, age, reply/error state and measured RTT to CSV. A new start
clears the previous measurement window. No reply is displayed as zero latency.

The same background worker also reads Windows' routed-interface counters once
per cycle, using `GetBestInterfaceEx` and
[GetIfEntry2](https://learn.microsoft.com/en-us/windows/win32/api/netioapi/nf-netioapi-getifentry2).
It shows inbound/outbound Mbps and KiB/s, packet rates, and local discard/error
deltas. Rates use the actual elapsed interval between cumulative counters.
The first reading, route/adapter changes, counter resets, unavailable adapters
and gaps over five seconds yield unavailable rates instead of a spike or a
fabricated zero. Traffic can still be shown when ICMP replies are filtered.
It is aggregate traffic on this PC's selected adapter, including other apps.
Console traffic is visible only when it crosses that adapter; direct PS5-to-router
traffic cannot be inferred from this PC's counters. These are not one-way delay
or per-game loss measurements. No admin capture driver or router change is used.
Export retains the last 60 paired probe/traffic samples, with empty cells for
unavailable rates; it does not export adapter MAC addresses or packet payloads.

**Traffic adapter** defaults to the route used for the probe destination. You can
instead select a specific adapter independently of the ICMP target. With an
owner-configured PC-to-PS5 shared Ethernet connection, select the PS5-facing USB
adapter to isolate that link while probing an internet endpoint separately.
Adapter selection is locked during monitoring. A missing saved adapter is shown
as unavailable; it never silently falls back to a different one. Refresh updates
the list without changing network settings. NetX itself does not enable Internet
Connection Sharing, change routing or apply firewall rules.

The developer CLI accepts `network_probe <IPv4> --traffic [interface-index]` for
a real one-interval Windows counter check; omitted index uses the probe route.
The real native counter/probe tool was compiled and exercised on the selected
PS5-facing USB adapter after the Windows header correction. It returned a valid
echo reply and available interface counters. Its idle interval showed zero
traffic; that is not a throughput test or shot-compensation acceptance. The
application binding also passed a compiler syntax preflight; seven focused desktop suites passed in run `261103182121-bafff5`.

For an optional PS5-through-PC test network, the PC needs one internet-facing
adapter and a separate Ethernet adapter cabled to the PS5. Windows Internet
Connection Sharing must be configured between those exact interfaces, with no
overlapping private subnet and no replacement of unrelated sharing settings.
The PS5 then selects Wired LAN with automatic addressing and runs its own
Internet/PSN connection test. This keeps the PC in the forwarding path, so it
must stay on; multiplayer/NAT acceptance remains separate. On November 3 the
owner's wired/USB-gigabit test setup passed both PS5 checks, and two bounded
local echo probes each returned in under one millisecond with counter traffic
in both directions. This is local-link evidence, not 2K server RTT, a throughput
benchmark or proof of a correct Auto Green offset. Private setup snapshots and
results stay outside version control.

- **Median round trip:** median ICMP RTT among replies in the last 60 seconds.
- **RTT variation:** the 95th-percentile RTT minus the median, in milliseconds.
  This is a descriptive variation measure, not an RTP interarrival-jitter metric.
- **Unanswered probes:** timed-out ICMP requests divided by replies plus timed-out
  requests. Local probe errors are counted separately. Filtering and rate
  limiting can cause missing replies; this is not proof of lost game packets.

These are **PC-to-destination** measurements. They do not measure the PS5's
entire path through Internet Connection Sharing, a game's UDP response time,
capture-card delay, detector processing, Titan USB delivery, rendering or server
shot evaluation. Ping to a public endpoint is not the game-server RTT. An RTT
cannot establish one-way delay by itself because its two paths can differ.
Windows reports ICMP RTT in whole milliseconds. See Microsoft's
[IcmpSendEcho2 contract](https://learn.microsoft.com/en-us/windows/win32/api/icmpapi/nf-icmpapi-icmpsendecho2)
and [RFC 2681](https://www.rfc-editor.org/rfc/rfc2681.html).

Download throughput (Mbps) describes capacity. It does not tell Apollo when to
release Square. Packet timing can reveal congestion, changing delay and unstable
conditions; it cannot repair an undetected meter or establish an exact shot
offset without gameplay observations. Whether this probe tracks the delay that
matters to a particular game still needs validation.

## Calibrating suggestions

1. Select Green Meter in Apollo's Python panel and use the same shot, character
   and game settings throughout a profile. Give **Shot profile** a descriptive
   name; changing game or shot settings calls for a different profile.
2. Start monitoring the same destination. Wait for at least ten replies.
3. Tune Green Meter's existing **Timing** control until several actual shots
   work well. Select **Mark current timing as good** to record the current
   median RTT together with that timing. Apollo takes this as the user's
   assessment; it does not detect whether the game awarded a green shot.
4. Under different naturally occurring network conditions, tune and mark a
   second known-good timing. The recorded RTT range must span at least 5 ms.
   No artificial network delay is introduced for calibration.
5. Once enough consistent observations exist, the panel displays an experimental
   timing to test. With live meter vision, **Apply suggested timing once** writes
   the ordinary Timing control. You can still change it yourself. NetX never
   changes the selected script, starts vision, enables feedback or modifies a
   Titan memory slot.

**Follow calibrated timing (experimental)** requires at least three marked
known-good timings, the same fit/quality checks and live vision. It is unchecked
at startup and is not saved as an enabled preference. Its maximum adjustment
is 25 ms from the timing at enable, rather than repeatedly moving another 25 ms
on each refresh. The normal licensed planner applies updates on its next meter
cycle, preserving an acquired shot's target. Poor/stale/out-of-range readings
pause changes and keep the last value; stopping monitoring/vision, a manual
timing edit, a context/adapter change, or a rejected update disables following.
Stop never restores an earlier offset mid-shot. Follow changes timing, not the
release-point percentage or output permission. It is an experimental correlation
from user-marked good shots, not an automatically measured game-latency model.

The local pipeline readout shows processing time and age since Apollo's capture
timestamp. This excludes buffering that occurred before that timestamp and does
not measure display or console delivery. The existing feedback router already
subtracts source age from a scheduled release; this work does not subtract it
again or assume that half an ICMP RTT is the required shot adjustment.

Calibration is grouped by probe IP, routed adapter, named shot profile, capture
source/mode, script path/modification time, raw detector settings, meter backend,
release-point percentage and Titan/Remote Play transport. Those
settings changing prevents unrelated observations from being combined. The
saved observations live in `netx.ini` beside Apollo's other settings. Clear this
calibration removes only the current group; at most 100 observations are stored.
The user must distinguish game/shot changes and changes of location or network
that cannot be inferred from these settings.

The fit is a straight line through the recorded RTT/timing pairs. It is not a
game-specific latency model. Slopes larger than 2 ms of timing per ms of RTT,
or fit residual RMS above 5 ms, are rejected. The current median must lie inside
the observed range: there is no extrapolation. The result stays in Green Meter's
existing −350 to +250 ms range and is limited to a 25 ms change from the current
setting, with that limit disclosed in the panel.

Suggestions and recording pause with fewer than ten replies, a reply age above
2.5 seconds, any probe errors in the last minute, more than 10% unanswered probes,
or RTT variation above 10 ms. These are initial engineering bounds rather than
validated NBA 2K calibration thresholds. Poor or inconsistent known-good samples
should be cleared and collected again.

## Implementation and verification

`src/network/latency.h` contains the statistics, suggestion and bounded-follow policy;
`traffic.h` contains counter-delta rate calculations.
`latency_monitor.cpp` owns the Windows probe worker, with no dependencies on
capture or Titan. `src/app/network_timing_panel.cpp` owns the UI and calibration
storage. The application's meter-context callback is read-only; a separate
timing callback uses the ordinary control/settings path and refuses
updates without fresh live meter vision. Per-script licensing, physical-hold,
freshness and native output gates are unchanged. No paid-engine source or
signed descriptor change is required by the monitoring/control integration.

The network suite exercises synthetic statistics, stale/missing/error cases,
calibration interpolation and rejection, bounded suggestions, input validation,
nonblocking Stop, cancellation of late replies, restart, and the initially
inactive UI. These fixtures are not live-network evidence. Separate real probes
and desktop observations are recorded under `artifacts/netx/`.
