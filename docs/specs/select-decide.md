# Seven-key selection and Decide (#64)

Compare beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30 under src/bms/player/beatoraja (select/MusicSelectKeyProperty, MusicSelectInputProcessor, skin/property/EventFactory and decide/MusicDecide). Use independent simulated events and clocks. Keep native settings access and existing single-song scope. DP and practice remain unavailable. Never turn their song commands into normal play.

- Use the same seven-key actions for both sources. Odd lanes open folders, 1 plays normally, 5 starts [autoplay](autoplay.md), 6 cycles and 7 launches [replay](replay.md), 2/4 back. Keep configured navigation priority. Repeat held digital scrolling after 300 ms then every 50 ms, without OS repeats. Analog ticks remain discrete. Reset on focus loss, disconnect and screen or panel changes.
- START, SELECT and both override navigation. Test random +, random - modulo ten, gauge and fix forward modulo six and five, seven assist toggles in lane order, then BGA, shift, auto timing, duration -, offset -, duration +, offset +. Repeat duration with acceleration after 50 repeats. Check bounds and direct skin event directions against key changes. Keep existing profile limits. Remove client menu hints and synthetic selection labels.
- Expose the selected chart's best lamp, EX and minimum BP to the skin using verified local identity. Clear stale data on folders, missing rows and read failures. Avoid per-frame database reads. Check row identity across return, retry and cursor reload.
- Decide uses whole elapsed milliseconds. Start fade at the first observation strictly past scene time before processing input. Otherwise strictly past input time allow held odd keys or Open to skip and Escape or START+SELECT to cancel (cancel wins). Ignore changes during fade. Exit strictly past fade length. Carry held confirmation by source, permit release before the gate and preserve START into loading. Check exact boundaries and delayed frames.
- Exercise original local skins and table rows in isolation, record coverage and differences. No JVM runtime dependency.

## Boundary cases

BEAT_7K only. F2 is exempt as the native configuration entry point per settings.md. Keep F2 settings and its warnings. With no panel, replay cycling (lane 6 or keyboard 4) precedes configured navigation, which takes priority over remaining lane aliases. On songs ignore lane 3, use 4 for Back, 5 for autoplay, 6 for replay cycling and 7 for the selected replay or ordinary play if empty. Ignore DP events 43/54 and unsupported mode launches. See the [selection action audit](selection-actions.md) for pointer coverage. OR system buttons by source (START bit 1, SELECT bit 2). Each physical down edge acts once. The latest repeating press owns repeat until its release or a context change. Drop repeats on panel transitions without synthesizing lane presses. Drop modifiers and Decide holds for disconnected sources, both on blur. Keep calibrated axis ticks independent. Apply one immediate step, one per poll strictly past the deadline, reschedule from that poll. Duration repeats 1–50 step one, 51 onward ten.

| Panel | Lane 1 through 7 in order | Direct event |
| --- | --- | --- |
| START | random +, random -, gauge +, unused, speed fix +, unused, unused | 42, 40, 55 |
| SELECT | custom judge, constant, judge area, legacy, mark, BPM guide, no mine | toggle 301–307 |
| Both | BGA + (wrap 3), gauge auto-shift + (wrap 5), auto timing toggle, duration - (1–10000), timing - (-500–500), duration +, timing + | 72, 78, 75, 59, 74 |

START plus scratch steps the [score target](rivals.md#fixed-selection-133) through event 77. Rival selector clicks use event 79. Both choices last for the session.

Use resolved click sign for cycles and clamped steps. Retain direct cover/lift toggles. Only explicit click targets may persist changes.

Follow [cursor restoration](chart-selection.md) on restart including duplicate occurrence and deepest surviving parent. Refresh on highlight change and return from the play session (including retries), not external database edits. Read once per stable row off the UI thread after digest verification, using SHA-256 history for the latest rules. No record means lamp 370 zero and absent numbers 71/76. Ignore obsolete completions.

Floor elapsed time since entry and since fade start separately. Use Decide JSON input, scene and fadeout (zero if absent). Held level including carried confirmation counts without another edge. Release before input suppresses skip until re-press. Cancel returns to selection after the same fade. START held from either source keeps preparation adjusting and prevents READY until released. Report only aggregate local results under AGENTS.md isolation.

For song bars compare select/BarRenderer.mousePressed and skin/json/JsonSelectSkinObjectLoader. When no panel is active, use the skin's zero-based clickable entries in declaration order and inclusive visible bounds. A left click moves to that bar and opens it with no carried key, a right click backs out. Direct buttons take precedence. Test off-center rows, missing songs, panel blocking, parent return and a real table. Check all ten layout IDs can round-trip through history. Expose play, clear and fail counts with the best EX judgment breakdown for the same rule partition. Hide unavailable records.

Absent input, absent scene and absent fadeout each use zero. Profile duration bounds are 1–10000. The signed events in lane order for START are +42, -42, +40, none, +55, none, none. Both uses +72, +78, 75, -59, -74, +59, +74. Layout means random index 0 through 9. Without history keep 77–79 (plays, clears, fails) zero and 80–84 (PG through miss) unset. Lamp index zero denotes no play. Cancel leaves the same row as retry.

BarRenderer.input maps BEAT_7K slot 7 (Scratch, UP) to the same positive movement as cursor Down. BarManager.move(true) increments the row index. Slot 8 (Scratch 2, DOWN) matches cursor Up.

Remove the confirmation label. Keep the missing-file status required by [SP browsing](sp-tables.md), including when a chart disappears after scanning. The F2 hint remains for invalid profiles or missing controller system bindings.

## Decide composition (#85)

Use the installed type 6 JSON destination array in order, including repeated
destinations. Resolve image sources by ID, using the first sorted PNG as in
the pinned #82 fixture or a literal edited path. Require the declared
background. Omit unavailable optional layers. Snapshot decoded chart text,
explicit difficulty (zero for unknown), level and available stage art before
the first frame. Use the declared bitmap fonts and horizontal compression
for overflow 1. Leave absent text empty. For ref 1003 use the selected table level followed by the table name, as in
PlayerResource.getTableFullname. Leave it empty outside a table song row.

Stamp timers 1 and 2 on the first controller observations past the input
gate and starting fade respectively. Floor each elapsed difference in ms.
A missed draw must not restart either timer. At the first observation past
fade, dispatch once and draw the incoming scene at zero. Carry system holds
without replaying confirmation as a play edge. Compare scene and clock
independently of #82 pixel and dispatch checks on all 19 samples. Attribute
incoming content separately. Publish only anonymized counts.

Keep the selection window mapped and preserve the last completed frame
while preparing the next scene. Reuse the launch snapshot for loading.
A setup error must report failure and leave selection usable. Track system
button changes during fade even after committing to a destination. Releasing
one source leaves the other active. Apply the loading chord rule from #64
to the remaining levels. Never synthesize a lane press on entry.

## Song buttons (#191)

Use the [original play and autoplay buttons](selection-actions.md) for single
songs. Either direction of 15 or 16 requests lane 1 or 5 behavior respectively,
without a held lane in Decide. Preserve manual history, autoplay exclusion and
the existing retry and return rules. A direct replay click requests only the
specified slot. Never substitute manual play for practice or a missing replay.

Use the top painted interactive hit, including during popup transitions.
Consume these button hits through the positive skin input delay in milliseconds
since entry or resume. Use the last sampled frame and accept strictly after the
delay. Absent or zero delays allow immediate clicks. Separate bar navigation
keeps its existing timing.
Require a focused, current event outside the editor, modifier panels, rival
editor and pending course recovery. Require the same available song across hit
resolution. Consume rejected button hits without opening bars, folders or
courses. Retain chart identity and mode validation at launch.
