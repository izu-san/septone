# Input-to-sound baseline

[Issue #45](https://github.com/izu-san/septone/issues/45) provides
[software instrumentation and synthetic checks](../../tests/experiments/45/README.md)
for the [audio probe](audio.md) and [gameplay](play.md).
[Issue #109](https://github.com/izu-san/septone/issues/109) owns the precision
measurements and qualification described below, including gameplay with BGA,
external capture and paired overhead measurements. Software checks alone
cannot establish physical latency. Keep the two paths separate and leave
judgments, offsets and buffer defaults unchanged.

## Qualification

The owner approved the electrical limits and sample count before qualification
data. For each configuration and workload collect 1,000 intended audible attacks
after 10 s of warmup. Count a simultaneous chord as one attack for electrical
onset and count each member separately for software delivery. Require electrical
p95 <= 15 ms and p99 <= 20 ms including the upper uncertainty bound, total timing
uncertainty <= 0.5 ms, zero losses, dropouts and xruns. Report acoustic results
separately. Missing required evidence leaves qualification unverified.

## Runs

Use the same seeded schedule (seed 45, uniform integer jitter of -4000 to +4000 us per interval, retain the schedule) and predecoded marker samples. Space isolated
presses without BGM (idle) 500 ms apart, seven-key chords 125 ms apart and alternating scratch
directions 50 ms apart in gameplay (repeated scratch key taps in the probe). Enable identical BGM for chords and scratches. Release halfway through each interval. Run each with
video off and on in gameplay. The probe has no video. Repeat with a two-second
presentation stall starting at attack 101 and separately exercise overflow and
retry outside qualification. Require a visible loss flag on overflow and zero
stale starts after reset. Keep rendering, chart, seed and device settings fixed
within paired runs. Record actual attack times and schedule deviations.

Record build, kernel, SDL and PipeWire versions, controller transport and polling,
graph nodes and routing, sink, converter, transducer, capture rate and microphone
distance using anonymous labels. Separate requested rate and frames from observed
stream rate, graph rate and quantum including changes. Split configurations on
renegotiation and repeat incomplete runs. Report missing fields as unverified.

## Software trace

Use generation and sequence IDs from the stimulus ledger through enqueue and
first mixed marker frame. Preserve raw timestamps before judgment correction.
Bracket SDL clock reads with monotonic reads at start and end and every second.
Interpolate offsets for event timing. The owner retained the conservative
clock check. Add the largest bracket half-width to the full range of offsets
across the recording, including gradual drift. Reject totals above 500,000 ns.
Report the maximum leave-one-out interpolation residual for diagnostics only.
Even a zero residual cannot qualify a recording that exceeds this limit.
Electrical qualification still requires common-clock capture and a total
uncertainty budget covering all sources.
Reject discontinuities and missing anchors. Report capture to dispatch, dispatch
to enqueue and enqueue to callback consumption separately in microseconds.
Record the first mixed frame index within its block. Estimate presentation from
the block anchor in audio.md plus frame offset divided by stream rate. Report
graph delay separately and never add it twice or infer physical onset.

Use bounded preallocated trace storage and drain off the callback thread.
Count trace overflow separately and invalidate incomplete traces. Compare five
paired runs alternating trace order with identical external capture and load.
Report the largest absolute paired p99 shift and xrun counts. Mark overhead
unverified without pairs. This empirical bound applies only to those trials.

## External capture

Use an isolated bench with a programmable contact fixture and a simultaneous
multichannel recorder at >= 96 kHz. Capture the actual contact edge, isolated
line output and optional microphone on one sample clock. Follow AGENTS.md
before any hardware access. No desktop input or live session endpoints.
Use an isolated pulse calibration before and after each run to measure channel
skew. Subtract measured skew and bound residual skew, sample quantization,
clock tolerance and onset sensitivity together. Keep host and recorder intervals
separate. Never subtract timestamps from unrelated clocks.

Use a dedicated marker channel free of BGM. Detect first contact crossing at
half swing and first absolute marker crossing at 10% of calibrated peak in
the continuous capture. Decode a unique run-local attack ID from a <= 8 ms
marker with a common leading pulse and checksum. Require 1 ms preceding silence.
Match by ID even after the next contact. Record a 1 s tail. Reject overlap.
Check 5% and 20% crossings for sensitivity. Reject clipping, ambiguous matches
and noise above the lowest threshold. Count missing markers as dropouts and
missing expected software events as losses. Check each chord voice in software.
Report microphone propagation as part of acoustic latency.

## Acceptance checks

For each stage and cell report expected, matched, missing, duplicate and invalid
counts, xruns, dropouts, median (average middle pair), nearest-rank p95 and p99
and maximum. Never replace missing observations with zero. Reject negative
durations, duplicate IDs and unexpected generations. Test known synthetic
intervals, even and odd counts, empty data, rank boundaries, clock skew,
missing events, trace saturation and retry. Synthetic results verify analysis
only. Exercise real charts and skins separately under desktop isolation.


## Validity controls

Only simulated delivery is available on the development host. For a separately
authorized bench, route a dedicated controller through an approved read-only
event filter to an isolated relay that emits equivalent SDL edges in the test
process. Include relay delay in the total and report filter-to-dispatch timing
on the host clock. Label this a relay configuration. Native keyboard delivery
and contact-to-SDL remain unverified. Route both clients through a private
PipeWire graph to a dedicated bench DAC. Without isolation and authorization
skip the bench entirely. Keep raw traces and recordings private and inspect
exports for aggregate values and anonymous labels only.

Any invalid observation blocks qualification. Require all eight equal-width
callback phase bins represented, using dispatch relative to block boundaries.
Report p99 minus median and separate stall maxima. Fail any run with a stall attack over
20 ms including uncertainty even when the overall p99 passes. Report paired overhead
above 0.5 ms as inconclusive for instrumented qualification. Require chord
contacts within 0.1 ms and report first-to-last mixed frame spread. Allow adjacent blocks. Fail any
chord spanning more than one block interval. Test both boundaries. Report every attempt and exclude only documented bench faults. Count gaps in a continuous reference tone on the other
channel and incomplete marker waveforms as dropouts. Inject late IDs, missing
tails, tone gaps and chord voices delayed by one and two blocks. Report both spreads. The one-block case passes the spread check and the two-block case fails it.

Generate the chart from the retained schedule. Enable tracing for qualification.
Use only lane one for chord contact timing and the left marker channel. Mix
the remaining six voices on the right with the pilot tone. Reserve the pilot
frequency band by filtering all other right-channel content including BGM
during fixture generation. Verify pilot recovery against a gap-free reference.
Keep combined signals below clipping. Cross-check fixture sequence, delivered
edge and selected note ID one to one against the chart. Reject drift causing
a different selection, repeated IDs or ambiguous mappings. The electrical
result describes the designated lane only.

## Software tuning before qualification

[Issue #47](https://github.com/izu-san/septone/issues/47) uses a
[paired virtual comparison](../../tests/experiments/47/README.md).
During active manual playback the session requests a 1 ms sleep after
publishing state. Retain 2 ms for inactive playback, autoplay and replay.
Keep judgment clocks, timestamp correction, queue budgets and output
settings unchanged. More frequent wakeups may increase CPU use.

After playback stops the trace footer reports cumulative callback counters
across generations. Count each command whose target frame precedes its
consumption frame. Split audition commands (`late_audition`), endpoints
including mute changes and extra sounds (`late_endpoint`), and background
starts (`late_bgm`). These include immediate commands and do not imply
audio loss. At accelerated speeds a skipped song frame can count as late
even at the first available output frame. Count buffers with due commands
remaining at the final frame
after the 256-command budget separately for input (`deferred_input`) and
background (`deferred_bgm`). A deferred command can later count as late.
Older files omit these counters. Rejected commands and voice losses remain
separate. Hardware limits and final qualification stay with #109.

## Linux software checks

The standard Linux SDL timer can use CLOCK_MONOTONIC_RAW while PipeWire
and Septone use CLOCK_MONOTONIC. Use the [measurement build](../../tests/experiments/45/README.md)
for a common host clock. Keep stock results separate and apply the same
500,000 ns full-range gate to both.

On the first PAUSED or STREAMING notification with a valid node ID on
the owning PipeWire loop, OutputPolicy requests SCHED_OTHER only when
the loop inherited SCHED_IDLE. Preserve reset-on-fork and nice. Never
change the opener, affinity or real-time priority. Playback continues
on failure. After stopping the loop, copy the node ID, original and
observed policy and errno to the optional trace. A failed or unknown
transition cannot pass the scheduling check.

Capture the follower counter externally on the same private graph.
Use the driver cycle clock because the follower signal may be stale.
Match the node ID and Septone name between trace anchors. Require a
baseline at or before the 10 s boundary, observations at most 25 ms
apart through at least 100 ms past final consumption, and no counter
regression. Reject any observed xrun including warmup. Report the peak
and measured delta separately. Do not pool nodes across reconnects.

Software checks require a valid scheduled trace, ordinary output policy,
complete profiler evidence and a separate complete pilot check with no
gaps. This cannot establish physical latency, absence of driver xruns
or valid coverage outside the observed interval.
