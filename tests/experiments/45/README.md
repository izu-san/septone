# Software latency trace

Follow [desktop isolation](../../../AGENTS.md) and the
[protocol](../../../docs/specs/input-sound-latency.md). In the isolated
environment, set `SEPTONE_LATENCY_DIR` to an existing private writable
directory for the audio probe or manual gameplay. Omit it for the control.
The opt-in `audio_device` target exercises a stall, future timestamps and
retry using simulated events. Its artificial future timestamps intentionally
produce invalid delivery intervals. Never qualify from this stress run.

After playback stops, process each private file independently.

```bash
python3 -B tests/experiments/45/latency.py < "$trace"
```

Each file has up to 16,384 observed attacks. IDs start at zero within the
file. Probe retries advance generation. Gameplay recreates the engine and
file per attempt. A missing footer or storage overflow invalidates the file.
Compare against the stimulus ledger separately to detect missing inputs
before dispatch. Never publish raw traces.

The report groups the following durations by generation in microseconds.

- Delivery starts at the mapped SDL timestamp and ends at live attack handling.
- Dispatch ends immediately before publishing the first keysound command.
- Queue ends at callback consumption. Rejected commands never reach this stage.
- Graph includes the PipeWire delay estimate and queued and buffered frames.
- Estimated runs from mapped capture to the first scheduled voice frame using
  the 48 kHz block presentation anchor. It already includes graph delay.
  Silent leading PCM, physical input and speaker onset are outside this measure.

Use `ctest -R 'Latency[.]|latency_statistics'` in the isolated build directory
for deterministic checks. The 8,000-command test compares the samples with
tracing enabled and disabled. It does not measure timing overhead.

File counters cover skipped PipeWire buffers and all rejected commands,
including releases. These counts cannot substitute for a device xrun count.
An unsubmitted attack can be a silent key. Verify its expected sound against
the chart before interpreting it as loss. The graph estimate starts at the
PipeWire clock sample and overlaps other stages. Never sum the columns.

The final four event fields preserve raw SDL ticks, the bracketing SDL reads
and the monotonic clock sample in nanoseconds. Per-event samples alone do
not verify clock stability through periods without input. Per-lane software
statistics do not establish chord-level electrical latency.

The file-wide counters include warmup and retries. A failed voice start
increments `voice_loss` even for background music. Each callback contributes
at most one skip. Software `observed` counts dispatched attacks. A missing
stage may correspond to a silent key, unmuting a sustained voice or a
reverse-scratch release. Inspect the chart and input ledger before attributing
the cause. The maximum bracket half-width is rounded up in nanoseconds.

## Scheduled software workloads

Run only inside the isolated test environment with a private display, session
bus, PipeWire graph and null sink. Build the optional `audio_device` target.
From the source root, use a fresh directory for each run. Set `BUILD` to the
isolated build directory. Choose `idle`, `chords` or `scratch`. For a stall run
set `SEPTONE_PROBE_STALL=1` before launching. Unset it for ordinary runs.

```bash
set -eu
run=$(mktemp -d)
python3 -B tests/experiments/45/workload.py scratch "$run/input"
mkdir "$run/trace"
SEPTONE_PROBE_SCHEDULE="$run/input/input.txt" SEPTONE_LATENCY_DIR="$run/trace" \
  timeout 550 "$BUILD/audio_device" --audio "$run/input/probe.bms" >"$run/log"
python3 -B tests/experiments/45/latency.py --ledger "$run/input/ledger.json" \
  < "$run"/trace/latency-*
```

The injector waits 12 seconds from thread startup. Warmup lasts 10 seconds
from the first PipeWire process callback. The full file includes startup and
retries. Use `measured` for attacks captured at or after that boundary.
Callback entry determines the skip phase. A retry within a stream does not
restart warmup. An absent phase or a count mismatch invalidates ledger analysis.

The ledger compares lane order and counts. It reports maximum deviation from
the planned times relative to the first attack. It cannot disambiguate a lost
attack replaced by another on the same lane. A chord spanning more than one
block interval increments `split_chords`. The generated chart reuses the same
short pulse per lane. This exercises the software queue without physical
marker identification. The optional stall starts on attack 101.

Clock anchors bracket a monotonic read with SDL ticks during initialization,
at approximately 500 ms intervals on the input loop and at export. The analyzer
interpolates offsets, refuses extrapolation and rejects gaps over one second.
Offset range plus maximum bracket half-width must fit the 0.5 ms budget.
Older traces without anchors retain their original mapped timestamps.
The audio history records the first mixed block of each observed graph tick
period, stream rate and stream frame count. Unknown or unexpected stream rates invalidate analysis.
Stream block size alone cannot establish graph quantum. Investigate any
configuration change before interpreting distributions.

The default analyzer refuses results when the full offset range plus the
largest bracket half-width exceeds 500,000 ns. For investigating gradual
drift, `--diagnostic` retains the interpolated software statistics and
reports `clock.within_budget=false` when that limit is exceeded. Such a
result cannot qualify. A single adjacent offset step plus the largest
half-width above the same limit still rejects the file in diagnostic mode.
The clock check alone cannot validate the full uncertainty budget.

Use the narrowest of three bounded clock reads at each anchor. The maximum
leave-one-out interpolation residual compares each interior anchor against
the line through its two neighbors. It is diagnostic only. The default
budget continues to use the full offset range. Rate history stores the
minimum and maximum stream frames per rate pair to handle alternating
resampler requests. Reject rates other than the offered 48 kHz stream rate.

The optional `stall` section groups events by actual renderer sleep windows.
`max_capture_spread_us` describes synthetic event delivery. A spread over
100 us increments `wide_chords`. When a chord spans more than adjacent
blocks, frame spread is unavailable. `valid` applies only to software
trace consistency. Inspect `issues` before using any distributions.
No software report qualifies physical latency.

One frame of variation within a rate pair is allowed for resampling.
A wider range begins a new history entry and prevents pooling the run as
valid. Inspect such changes even during startup. Warmup-only skips remain
visible and do not invalidate the measured interval. Voice loss and command
rejection counts are conservative file-wide checks.

## Common clock and PipeWire diagnostics

In an isolated Linux environment with Python 3.12+, CMake, Ninja and
SDL build dependencies, use the official SDL3-3.4.22.tar.gz source
release and a new private output directory. The helper verifies the
archive digest, edits only the private Unix timer copy to select
CLOCK_MONOTONIC, builds SDL and configures the client. Use no dynamic
library overrides. Verify the running client's sole mapped SDL library
against sdl.sha256. Record its identity privately.

```sh
python3 -B tests/experiments/45/build_clock.py "$archive" "$output"
cmake --build "$output/client" --target audio_device septone -j 6
```

For one traced stream, start PipeWire 1.6.12's profiler on the same
private pipewire-0 remote before launching the client. Use a fresh
directory and keep all logs private. Stop it after the stream closes.
Keep the graph and node stable and record scheduler class and nice at
the start and end. A trace with an unsuccessful policy change remains
useful for diagnosis. A missing profiler, early exit, malformed capture
or incomplete coverage cannot establish zero xruns.

```sh
pw-profiler -r pipewire-0 -J > "$run/profile.json" &
profiler=$!
# Run the scheduled client with tracing here, including the tail.
kill -INT "$profiler"
wait "$profiler"
python3 -B tests/experiments/45/latency.py --ledger "$run/input/ledger.json" \
  --profiler "$run/profile.json" < "$trace"
```

The output header gives node ID, scheduling class before and after
setup (including reset-on-fork), and errno. The analyzer checks the
matching Septone follower and flags counter increases separately from
skipped client buffers. The profiler command expects one JSON object
per line with a terminal empty object. Inspect only private recordings
from the same isolated run. Never combine simultaneous clients.

The existing valid flag covers the trace and any supplied profiler
data. Only supply --pilot-gaps with the observed count from a complete
independent pilot check. Without it software_checks_passed stays false,
including for the standard reusable-pulse probe. Evaluate phase coverage,
marker identity, scheduling stability, format and physical criteria
separately as specified in the protocol.

Under the same desktop isolation with a fresh private graph, run the
opt-in scheduling regression with an unprivileged account that can
leave SCHED_IDLE via RLIMIT_NICE and has no CAP_SYS_NICE. Use the
generated chords probe chart. The script starts disposable children
and requires both restoration and denial. It checks the opener and
loop policies in flight, then compares the trace node and observed
policy against the independent profiler and scheduler observations.

```sh
timeout 45 python3 -B tests/experiments/45/check_output.py \
  "$output/client/audio_device" "$run/input/probe.bms"
```
