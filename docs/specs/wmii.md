# Single-song stage (#65)

Use the active seven-key and single-song result pack in destination order.
Evaluate duplicate destinations independently on each snapshot, including
draw predicates, offsets, timers, digit sheets, text and sprite animation.
Insert BGA and notes at their destinations. Clip mapped tap, scratch and LN
art to the visible lane with lift and cover. Drive gauge, feedback and
combo from the published attempt. Keep diagnostics for loss, adjustment
blocking and save errors separate. Missing optional artwork must not
terminate a frame or expose stale state.

Use scene microseconds for READY, play, failure, result updates and fade.
Keep song timestamps for scrolling and judgments. Reset transient state
between attempts. Use frozen scores and optional prior records on result.
Keep missing history distinct from zero. Graph selection changes the displayed
series only. Preserve existing simultaneous input and held retry routing.
Keep devices, timing, judgment rules, courses and JVM independence unchanged.
The sole score summary correction is stopped-run BP, including 177 on
Result, the new row and subsequent 176 when that row wins.

Check synthetic ordered dispatch, missing values, timing boundaries and
lane clipping. Exercise graph, held inputs, transitions and render stalls
with simulated clocks. Compare #82 at 2560×1440 against e58f5f889784d3efd5891bb98b1e1615f5faed30
with the same fixtures and RGB threshold of two. Record residual pixels,
object mismatches and handoff gaps by state for #74. Any mismatch blocks
equivalence.

## Acceptance contract

* Each new stage owns its skin and timers. Publish scene time, song time,
  key state and outcome together under the stage mutex. Loading starts at
  scene zero. Adjustment delays READY (40) until release and load gates pass.
  Audio start sets play (41). Failure uses the close clock. Retry discards
  the old stage before resetting time and judgment data.
* Result entry freezes EX (101), BP (177), lamp (370 and clear flags),
  max combo and gauge history. Use pre-save EX (170), BP (176) and lamp
  (371) for previous digits and update flags, only on successful save.
  Use the history table below. Check improvements and ties separately.
  Start result timers 150/151 on entry and rank timer 152 on entry for WMII (zero ranktime).
  Key 6 cycles the six graphs even alongside a close press. After the input
  gate a close or scene timeout starts fade (2). Test either side and equality.
  On the first tick strictly past fade, held 5 rerolls before held 7 retries,
  otherwise return to selection. The incoming stage owns time zero. Check
  continuous scene identity independently of outgoing capture.
* Clip at lane boundaries, draw cover in order including translucent overlap.
  Remove provisional lane, HUD, READY and summary blocks. Only client assist
  and diagnostic messages remain native. Require lane geometry and report
  missing sheets. Skip optional art.
* Compare identical simulated traces with and without stalls for identical
  mix, event timestamps, grades, combo, EX and gauge. Apply the #82 metadata
  rule and require zero pixels with any RGB channel delta above two for
  parity. Keep incomplete work open. Publish only anonymized counts with
  fixture identifiers and both revisions.

Copy under lock and release before evaluation, drawing or presentation.
Compare audio command times as well. Per-lane bomb timestamps (50–57)
and last judge (46) start on the scene tick publishing the outcome.
The audio and grading clocks retain the original song timestamps. Close
starts 3 on failure or 2 after finish margin. Reset all on new stage.
Use strict greater-than for input and timeout. Key 6 needs an open gate
and no committed fade. Nonzero ranktime (first press reveals rank in
MusicResult.input) is outside this pack's configuration.

Use zero as the first score comparison baseline, no prior lamp and no
BP delta without prior BP. First valid BP sets a record. A tie never
improves. Ignore unavailable updates on save error. Require the full
#82 route including load, adjustment, READY, play, failure, completion,
graphs, exit and both retries, plus missing and previous history checks.
Compare tint, alpha and blend with no masks. Test diagnostics separately.
Report missing note and digit art on stderr, skip optional decorations.

Use edge timestamps for key-on/off (100–107/120–127), gate hold
effects (70–77) on active LNs, and start 48 on full combo. Reset on
retry. Apply graph before close in either order within one pump. A failed
transaction yields no prior record in this client, suppress record flags
on failure. Show the reference baseline on a first play. Missing lane geometry
rejects play. Missing artwork degrades by skipping the affected draw.

Missing note or digit art fails verification. First EX must exceed zero to
improve, first played lamp exceeds no-play. Higher EX or lamp and lower BP
improve an existing record. Decide hands off to fresh play at zero.

Read holds at the transition tick. Retain Flow's pump batching, including
the difference when a graph edge arrives in a later pump during fade.
Audit remaining timer coverage with the frame inventory.

## Reference alignment

Compare the complete #82 sequence, including the first frame of each
incoming scene. Preserve actual prior-record availability in the client.
The result skin receives the reference zero baseline for a first score
and no previous BP. A failed history transaction provides neither field.
Use the frozen attempt to construct result graphs. Derive graph samples,
judgment effects and HUD fields from actual events and chart data.
Keep skin clocks independent of wall time and do not rescore events.
Apply result graph changes after the triggering draw as in MusicResult.
Check the first switched frame and the next frame. Keep the same input
gate, graph and close precedence, fade and retry decisions. Keep client
diagnostics separate from skin adjustment artwork. Use the same renderer
for interactive play and the test surface. Capture-only inputs supply
deterministic clocks, seeds and simulated events. Require zero failing
pixels, object differences and scene discrepancies for every sample.

| History | 170 | 176 | 371 |
| --- | --- | --- | --- |
| Successful first save | Show 0 | Blank | No play |
| Existing record including tie | Prior EX | Prior BP | Prior lamp |
| Failed transaction | Blank | Blank | No play |

Graph state commits before close within a pump. The triggering frame
still presents the prior graph, then the new graph becomes visible.
Leave during gameplay preserves the current session behavior, including
leaving before a judgment or mid-song without creating a new result.
Once the attempt is closing, retain its frozen outcome and finish margin.

Use the prior maximum combo and EX-derived rank when present. Ties
do not update. A first record compares against zero, with no BP delta.
On failed save suppress update flags and previous digits, use the neutral
lamp and show the native failure diagnostic. The parity set includes all
#82 frames without exceptions. Additional abort and pump checks preserve
the existing Flow contract. Check timers 1–3, 40–41, 44, 46, 48, 50–57,
70–77, 100–107, 120–127, 140, 143 and 150–152. Timer 42 is declared
but not started by the pinned seven-key player.

### Failure, redraw and timer boundaries

For a stopped survival run reaching Result, add unjudged heads to the
miss count in the saved summary and to BP. Exclude empty presses when
counting judged heads. Preserve the actual event trace, timing samples,
gauge and combo. A run abandoned before Result has no record. Compare
a stopped run against a completed run with fewer BP. A failed save
shows the native diagnostic alongside the neutral lamp.

A triggering frame means the snapshot published for that pump. Two
graph edges in a pump advance twice. The next pump publishes the final
selection even if the renderer skipped the preceding snapshot. Check
selection at exit too. The #84 implementation is present in this base.

| Timer | Scene clock behavior | Reset |
| --- | --- | --- |
| 44 | Start at full gauge on entry or on reaching maximum | Below full or fresh play |
| 140 | Start on play, advance with BPM and restart on a measure boundary | Fresh play |
| 143 | Start on the first tick strictly after the last note | Fresh play |

The stopped-run correction applies only to newly written BP summaries.
Keep grading unchanged. Existing rows remain authoritative as saved.
Schema 1 cannot reliably recover the original branch note count.
Include a legacy row in the comparison tests. The first successful BP
lights 332 even with blank previous digits and delta.

Translate input timestamps by adding the frozen scene offset sampled at
the audio presentation anchor. Clamp to zero. A new attempt discards
the anchor. Renderer stalls may drop snapshots but never delay input
processing. Read the held state after draining the transition pump,
including releases in that pump. A delayed input pump can therefore
choose a different destination. A delayed renderer cannot.

No key timers start before audio activation. READY and adjustment
inputs control settings only. Do not synthesize a judgment or a timer
when the audio anchor becomes available with a key already held.
Result edges compare their capture time with the gate. An edge at or
before the gate must still be held when the pump first passes the gate.
A later tap counts even if released within the pump.

Timers 140 and 143 belong to the input pump. As in the pinned rhythm
processor, consume at most one pending measure boundary per pump.
The renderer copies the resulting timer starts. A skipped draw cannot
delay a boundary. Leave during closing keeps the frozen result. Only
the explicit failure retry shortcut bypasses it.

A stopped attempt shows actual observed counts for 84, 114, 425 and
426. Field 177 also charges the remaining heads. The saved summary
includes those heads in its miss column so the schema 1 BP sum stays
consistent. No new events enter the timing distribution. Saving happens
once on transition. The open stage never retries a failed transaction.

### JPEG cues and integrated verification (#74)

For a local .jpg or .jpeg (ASCII case insensitive) with the FF D8 FF
signature, select FFmpeg's single-file jpeg_pipe explicitly. Require
that demuxer. Keep the protocol and format restrictions, size limits
and path resolution unchanged. Retain the first decoded frame through
the cue, including seek and retry. Other files keep normal detection.
Never expand a numbered sequence or open its neighbors.

Compare artwork and BGA pixels before and after adding large metadata,
check a late sample and cue replacement, and reject a truncated header
without reusing the previous frame. A truncated scan may fail or yield
the decoder's first frame. Verify the original affected cues privately.
On the integrated revision repeat the pinned frame route, mutation and
shared probes, rule traces and isolated client routes with real songs.
