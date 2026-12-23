# Seven-key single-song replay (#73)

Compare beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30 MusicSelectKeyProperty, MusicSelectCommand, MusicSelectInputProcessor, BMSPlayer, ReplayData and MusicResult. Use the existing seven-key rules and default manual save policy. Use a versioned native contract, without Java file import, course, practice or configurable autosave.

Select the first occupied of four slots on song change. Cycle occupied slots with key 6 or number 4. Key 7 opens folders, launches ordinary play without slots or launches the selected replay through Decide. On launch support held keys 2 (reuse layout and branch), 3 (reuse option with fresh seeds), 5 (reuse speed settings) for manual play, otherwise 6 and 4 raise playback gauge by one and two within supported gauges. During playback ignore live lanes, support autoplay speed controls and cancellation, show normal results and return without retry, saving history, updating bests or saving replay. Preserve user options. Result numbers 1–4 save an eligible manual attempt once per slot.

Store chart content identity, option values, placement and branch seeds and resolved choices, Unix seconds and ordered effective song microsecond lane events including direction, simultaneous scratch state and silent releases. Apply through the same judgment path before advancing past their timestamps. Bound sizes and times, check integrity, version, identity, options and reconstructed branch before playback. Fail closed on stale, missing or invalid selected data. Use atomic slot replacement only for explicit valid saves. Keep disk work off audio threads.

Check sparse selection, replacement and failure recovery, corruption and incompatibility, fresh reload with fixed traces including holds and scratch, placement, judgment offsets, gauge progression and result counts, playback isolation and subsequent manual play. Exercise real local assets under isolation and report differences.

Version 1 pins parser, chart-derived LN/rank/total, placement, judgment and gauge rules. Key by SHA-256 and slot. Store all initial LaneView fields and compare original counts on unmodified replay. Use effective time max(converted time, live watermark + 1), stable insertion order at ties, advance through T-1 before each event, no recalibration. Start neutral, retain final pressure until termination. Cap at 64 MiB, one million events and one million choices, -10 s through 24 h. Reject overflow. Compare traces across pump sizes and rate changes.

Sample held modifiers at Decide exit. 2 wins over 3, 5 combines with either and restores speed, fix, duration, cover and lift. Gauge modifiers add together only during playback, capped at Hazard. Manual variants follow existing history rules. Only completed unassisted manual results including failures can save. Aborts return to select. Refresh slots on return. Count unreadable files as occupied, report invalid loads instead of upstream manual fallback to avoid accidental scores. Allow explicit replacement, mark saved only after successful rename and permit retry on error. Exercise invalid options, stale files, failure recovery and history isolation.

Keep the established live late-input policy (flag loss and shift events behind the 20 ms watermark). Share advance-through-T-1 and edge application. Pump independence applies to the effective trace, not to OS delivery delays. Held Decide keys produce no initial pressure, require fresh presses. Recording overflow permanently disables saving for this attempt only. Include a separate rules ID (seven-1), bump on incompatible changes and retain golden judgment tests. Suppress editor updates for replay launches including manual variants. Use a same-directory temporary file, sync before rename and attempt directory sync after commit. Atomic visibility is required, power-loss durability depends on the filesystem.

Support skin button actions 19 and 316–318 (EventFactory.getReplayEventConsumer). Direct selection clicks request that exact slot through Decide, with the same validation and no manual fallback. On Result, hit-test the last presented replay rectangles in reverse paint order, normalized to window dimensions. Publish a bounded snapshot under the existing stage mutex. Require focus, the result input gate and the same eligibility and save-once checks as number keys. Ignore stale clicks across scenes. Check synthetic hit targets and the original skins under isolation.

A clicked empty slot fails closed. Bind the hit list to one Result stage and reject events before its start timestamp. Ignore clicks if the window pixel size has changed since presentation. Match Skin.mousePressed and SkinObject.mousePressed by testing drawn interactive targets from front to back, including rectangle edges. A successful save immediately consumes that slot for both input paths. Show failures and permit retry. Give result number shortcuts priority over custom bindings on press while always forwarding releases.

Version 2 appends the gauge floor to the options row. Version 1 reads as Assist Easy.

Version 3 appends signed Input timing in milliseconds after the gauge
floor. Versions 1 and 2 use zero. Keep canonical post-clamp event times
uncorrected. Full playback dispatches at those times and judges with
the recording's Input value once. Autoplay ignores Input. Manual play,
including a fresh run from a replay and both retries, uses the profile
value frozen at selection.
