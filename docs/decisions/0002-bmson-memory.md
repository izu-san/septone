# Memory for seven-key bmson audio

2026-12-23, adopted for [#74](https://github.com/izu-san/septone/issues/74).

The 18 real seven-key charts in four test sets require 217, 1,047,
1,601 or 2,205 MiB per song when decoded to 48 kHz stereo float. Thirteen
exceeded the original 1 GiB total. The union of referenced slices spans
the decoded tracks, and one large set has almost no silent blocks.

On 64-bit Linux, allow up to 2,560 MiB per bmson song, with each file
still limited to 1 GiB. Keep the text-chart and system-sound limits.
Charge each resolved path once, using the full reported duration rounded
up to output frames even if a clean EOF shortens the valid sample span.
Reject over-budget files before allocating. Above 1 GiB total, require
MemAvailable to cover the next allocation plus 1 GiB of headroom and
64 MiB for transient work. Apply the same check to each visible finite
cgroup v2 limit at the standard mount. Treat missing system information
or unreadable usage under a known limit as insufficient. Without visible
limits use the system estimate. Counting reclaimable file cache against
the cgroup may conservatively refuse a load.

Preparation is serial. Reuse the current bank on an unchanged retry.
Stop the device and release the old bank before preparing a replacement.
Unwind the partial song on error. Keep the callback's immutable spans,
bounded queues and voices. This avoids streaming deadlines, additional
worker synchronization and precision changes. The estimate cannot
prevent concurrent memory pressure, hidden limits or OS paging. A lower
cap would restore the original loading failures. Streaming would require
new ownership and underrun rules for arbitrary seeks and overlapping hits.
