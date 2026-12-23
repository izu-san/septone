# Player output comparison

This opt-in experiment uses the player mixer, device and software trace.
It does not launch the client or test physical latency. Follow the
[desktop isolation rules](../../../AGENTS.md) before starting any process.
Use a new private runtime, session bus, PipeWire daemon and WirePlumber
instance with no host endpoints. Repeat in a separate isolated environment
for each request. Do not run against the desktop graph.

Build the excluded output_comparison target. In each isolated environment
start two virtual outputs with the following command after WirePlumber
connects. Wait for both to appear in the registry.

```bash
for name in SinkA SinkB; do
  pw-cli create-node adapter "{ factory.name=support.null-audio-sink node.name=$name media.class=Audio/Sink object.linger=true audio.position=[FL FR] }"
done
```

Use 128 and 256 for frames. Use a fresh private writable directory for
SEPTONE_LATENCY_DIR. Start pw-top in batch mode before playback and keep
its output private. Check pw-link during each run for stereo links only
to SinkB. Record ERR changes for SinkB and Septone separately.

```bash
python3 tests/experiments/45/workload.py idle /tmp/stim
build/linux/output_comparison "$frames" < /tmp/stim/input.txt
python3 tests/experiments/45/latency.py --ledger /tmp/stim/ledger.json < "$SEPTONE_LATENCY_DIR"/latency-*
```

Use seed 45 and the same 1000 idle attack intervals. Each attack starts
a 240-frame stereo marker. Release halfway through each interval.
Poll clock anchors during the 10.5 second warmup and at both edges.
Inspect the observed format history, clock bounds, measured event count,
skips, voice loss, schedule deviations and delivery and estimated latency
distributions. Discard incomplete runs and changing formats. Keep the
ledger and raw output private. Do not draw causal conclusions from a
single pair or interpret ERR as an exact device underrun counter.
