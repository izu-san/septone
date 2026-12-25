# Prism notices and decisions (#141)

Help the player recover without interrupting play. Keep private captures local.
Use the [Prism roles](../development/prism.md) and the existing skin contract.

## Ownership and lifetime

The [rival inventory](rivals.md) covers Luxe_Flat selection,
WMII_FHD play7ac and Result. Preserve the modifier panel (option and timer 21),
target name, pace, difference and last match through opening, delayed reveal
and dismissal. The Result target fields 1, 151 and 153 fade in over 100–300 ms.
The [score bindings](history.md) suppress best values and updates on a failed
write. Neither a missing best nor a negative gap describes a local write failure.
The [replay slots](replay.md) show saved state and own their click rectangles.
Keep these fields and actions unchanged. Luxe_Flat Decide has no new message.
CourseResult retains aggregate score, gauge and miss data. None of these skin
bindings reports the client's queues, configuration failures or display trial.

| Source and trigger | Presentation | Recovery or expiry |
| --- | --- | --- |
| WindowLaunch problem after confirmation | Selection error with launch guidance | Navigate, back, retry or use rival shortcuts |
| Course check, completion, rejection | Selection progress or saved info, check warning | Cancel, move, edit options or check again |
| WindowAudio monitor | Selection error with F2 Audio Reconnect | Clear when output returns. Coalesce the same launch failure |
| ScoreSaves queue | Selection error with count and exit risk | Repair history. A scoring Result retries automatically. A full queue retries before play |
| WindowLaunch pending course | Selection error with exit risk | Confirm any course to retry. Keep the existing blocked quit on failed settlement |
| Menu and Matches | Selection error for unsaved matches or roster, warning for refresh or invalid config | F9 retries transient writes and may save edits. Conflicts remain quarantined. Preserve drafts and show pending writes during editing |
| Editor footer | Selection setup info or configuration warning | F2 opens settings. Clear as device and editor state change |
| Stage preparation | Information only when adjustment blocks readiness without a visible lane frame | Release START and SELECT. Include configured keyboard bindings |
| Active play | No native warnings | LossLog reports late input or audio loss once on leaving an affected game loop, including retry. Preserve the history flag. Never repeat on Result |
| Matched Result | Early exit info and independent pending match error | Keep until leaving. Selection reports remaining writes even with rivals off |
| Result and courseResult | Current attempt write error | Clear on success or leave. Retry a course from selection if still pending |
| Replay save failure | Result error | Retry an eligible slot with its number or skin button. Clear on success or leave |
| Settings draft | Inline conflict error and separate guidance or status warning | Preserve the draft. Resolve conflicts, retry saving or discard |
| Display trial | Keyboard decision in the settings footer | Esc or 15 seconds reverts to the editor. Fresh F10 after presentation commits and returns to selection |

Editor values, per-chart comparison details, scan progress inside the rival
editor and audio telemetry stay inline with the controls they describe.
No passive message receives input. Keep existing navigation, capture, repeat,
focus and timestamp gates. The trial pauses row focus. Its two fixed keys
are equally available. Enter, controller and pointer cannot confirm it.

## Composition

Build one prism::Notices snapshot per view from current conditions. Add a
severity and concise text. Identical text appears once. Errors precede
warnings and information, preserving insertion order within a level.
Replace immediately on change, without a fade, independent timer or backlog.
Modifier panels hide selection notices without draining queues. During
dismissal, Luxe_Flat slides panel destinations 1–3 offscreen on timers
31–33 over 300 ms. Wait until the panel leaves the viewport. A screen
change discards local messages and projects remaining risks from their owners.

Use an opaque panel, leading rail (double for errors) and written severity, 14-unit sans labels
and 22–26 unit rows in 960 × 540 coordinates. Cache the raster per renderer,
region, target size and content. Place Result rows over central artwork
between the data columns and below the pass banner on courseResult. Keep the start instruction below the BGA. Place
selection notices over the jacket area first, then above and below the
highlighted bar. In a large stack some neighboring bars and artwork are
obscured. Keep selection actions, the active bar and score fields clear.
Wrap longer guidance once. Summarize excessive technical detail in the UI
and retain launch diagnostics in the log. Keep settings status in the header.

## Regression checks

Exercise simultaneous early exit, score, match and replay failures, then
recover writes without removing early exit. Check failed and successful F9,
quarantine, locked score recovery, incomplete courses and exit risk. Compare
settled frames on white and black backgrounds, interrupt with an empty snapshot,
and resize. Verify trial countdown boundaries, stale input, cancel, timeout,
return focus and commit. Compare original skins at 960 × 540, 1280 × 720,
2560 × 1440 and 1024 × 768 with simulated input and clocks. Compare identical
play frames with and without loss. Keep private files out of the repository.
