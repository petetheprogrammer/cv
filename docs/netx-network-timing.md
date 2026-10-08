# NetX network timing

Availability: currently withheld from normal/customer builds. The instructions
below apply only to explicitly enabled private Debug builds. See
[internal tool availability](workspace-and-resources.md#internal-tools-withheld-for-now).
Existing NetX settings are preserved; normal Apollo builds cannot start probes.

Apollo's first NetX feature measures network conditions and **suggests** Green
Meter timing to test. It does not change shot timing or send controller output.
Open **Tools → NetX network timing**. The panel docks inside the main window;
View also lists it, and its placement is saved with the workspace.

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
   timing to test. Apply it yourself in Green Meter's Timing control. Network
   timing never writes that control, changes the selected Python script, starts
   vision, enables feedback or modifies a Titan memory slot.

Calibration is grouped by probe IP, named shot profile, capture source/mode,
script path/modification time, raw detector settings and meter backend. Those
settings changing prevents unrelated observations from being combined. The
saved observations live in `netx.ini` beside Apollo's other settings. Clear this
calibration removes only the current group; at most 100 observations are stored.
The user must distinguish game/shot changes and changes of location or network
that cannot be inferred from these settings.

The fit is a straight line through the recorded RTT/timing pairs. It is not a
game-specific latency model. Slopes larger than 2 ms of timing per ms of RTT,
or fit residual RMS above 5 ms, are rejected. The current median must lie inside
the observed range: there is no extrapolation. The result stays in Green Meter's
existing −150 to +250 ms range and is limited to a 25 ms change from the current
setting, with that limit disclosed in the panel.

Suggestions and recording pause with fewer than ten replies, a reply age above
2.5 seconds, any probe errors in the last minute, more than 10% unanswered probes,
or RTT variation above 10 ms. These are initial engineering bounds rather than
validated NBA 2K calibration thresholds. Poor or inconsistent known-good samples
should be cleared and collected again.

## Implementation and verification

`src/network/latency.h` contains the statistics and suggestion policy;
`latency_monitor.cpp` owns the Windows probe worker, with no dependencies on
capture or Titan. `src/app/network_timing_panel.cpp` owns the UI and calibration
storage. The application's meter-context callback is read-only.

The network suite exercises synthetic statistics, stale/missing/error cases,
calibration interpolation and rejection, bounded suggestions, input validation,
nonblocking Stop, cancellation of late replies, restart, and the initially
inactive UI. These fixtures are not live-network evidence. Separate real probes
and desktop observations are recorded under `artifacts/netx/`.
