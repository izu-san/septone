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
No device, timing, scoring, course or JVM runtime changes.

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
  Hide absent previous digits. Check improvements and ties separately.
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
and last judge (46) follow song events translated to scene time. Close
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
on failure. Use zero internally only for absent EX. Missing lane geometry
rejects play. Missing artwork degrades by skipping the affected draw.

Missing note or digit art fails verification. First EX must exceed zero to
improve, first played lamp exceeds no-play. Higher EX or lamp and lower BP
improve an existing record. Decide hands off to fresh play at zero.

Read holds at the transition tick. Retain Flow's pump batching, including
the difference when a graph edge arrives in a later pump during fade.
Audit remaining timer coverage with the frame inventory.
