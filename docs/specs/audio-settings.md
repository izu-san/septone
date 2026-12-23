# Player output (#46)

F2 opens one settings screen. A persistent clickable sidebar lists all eight categories. Left and Right cycle the entire sidebar. Up and Down traverse rows within keyboard and playback, audio or controller respectively. Keep F3 as a legacy in-editor controller shortcut. Preserve drafts and capture priority. Enter cycles System default and discovered
PipeWire Audio/Sink nodes, or 256 (default), 512, 64 and 128 requested
frames at 48000 Hz. Save through the existing profile transaction. Preserve
missing node names across restart. Reject ambiguous names. Retry refreshes
discovery and reopens scene audio. Keep settings accessible on failure.
Apply saved changes by stopping the old scene output before reopening.
Each play attempt including retry opens a fresh stream with the same saved
request. Never switch during play. Leave the standalone probe independent.

Resolve stable node.name to current object serial before explicit opens,
disable fallback and reconnection. Show missing targets, connection errors
and five seconds without progress with retry guidance. Abort failed play
without scoring. Show live scene stream rate, graph rate and quantum and
estimated delay separately from requests. Mark missing or stale data
unavailable and flag negotiated differences. No physical latency claim.
Publish bounded callback telemetry without locks or allocations.

Test profile migration, invalid values, cycling and health transitions.
Inspect settings at 960x540, 2560x1440 and 4:3. Exercise real assets,
routing, restart, rejection, removal, stalls and retry on a private graph.
Compare two stable quanta with identical seeded #45 software stimuli,
report latency percentiles, losses, skips and graph xruns separately.

## Routing and evidence

Use WirePlumber with two virtual sinks. Request dont-move and dont-reconnect
also for default, pinning the initial route until reopening. Verify links
on default change and removal. Refresh discovery on entry and retry, use
a fresh connection and bounded lookup on every explicit open. Test vanished
and recreated sinks and daemon restart. Commit before stop before open.
Failed saves retain playback. Failed opens retain the saved request and show
inactive status with Retry or System default. Valid quantum mismatch warns
and remains playable. Invalid format or connection blocks play.

Use the existing monotonic playback watchdog from open through the last
pre-result health check, including startup. Count successfully queued valid
frames. More than 5000 ms without progress fails. Shorter stalls preserve
existing song clock and judgments. Test boundaries and fresh attempt isolation.
Read one coherent last valid callback snapshot under the scene loop lock.
Use graph clock duration, clock rate and negotiated PCM rate. Estimate
delay as graph delay plus queued and buffered stream frames converted
at their respective rates. Clear on failure, format change or timeout.

Compare 128 and 256 on separate isolated graphs using the gameplay mixer and player output, seed 45,
at least 10 s warmup then 1000 idle marker attacks each, no video. Require distinct
constant observed quanta and rates. Report software delivery p50/p95/p99,
missing starts, skipped output blocks and per-node PipeWire ERR deltas
as xrun indicators per run. Mark unavailable counters unknown. Anonymize
all devices and use synthetic labels for captures.

Process runs on the thread loop without RT_PROCESS. Hide snapshots older
than 500 ms. Use descriptive results without causal claims.

Sidebar order is Song selection, Keyboard keys, Commands, Playback,
Audio, Controller system, Controller keys and Turntable. Existing row
actions and save rules in settings.md apply across the entire draft.
Esc drops only unsaved edits. F10 saves across tabs. F3 jumps to
Controller system or back to Song selection. During capture ignore
sidebar clicks, retain F2 cancellation and do not navigate on F3.
