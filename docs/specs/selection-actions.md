# Luxe_Flat selection action audit (#137)

Client 56b379b22c8a786c18995d8d7d8e67c4dfcc56e0, Linux, default music selection
layout (entry SHA-256 prefix f8153a4b8b44, local snapshot sampled 2026-12-25).
Expected meanings follow [selection](select-decide.md), [replay](replay.md)
and beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30
(`skin/property/EventFactory.java` and `skin/SkinProperty.java` under
`src/bms/player/beatoraja`). Upstream actions do not imply product commitments.
Keep the original controls under [#132](../development/skin-ownership.md).

## Reproduce

1. Under [desktop isolation](../../AGENTS.md), use SDL dummy video and audio,
   a fresh profile, the installed unmodified selection entry and a temporary
   one-row TSV without a cursor. Take the first existing row per extension
   BME, BMS and BML from the SP snapshot. Repeat separately. Use the
   `SelectionButtons.ClickForwarding` setup with a 960 × 540 window, original
   entry, folder depth 2 and null play root. Populate `record.details` from
   `bms::load(highlighted()->path, 0, true)`. Stop at confirmation.
2. Set focus active and set `controls.modifiers[0]` and `Selection::sample`
   panel together. Start at 1.6 s, advance 600 ms per sample with active
   view and BGA visibility. Inspect items on entry and again after one step.
   Return to 0 for two samples between panels. Inspect original destinations
   and callbacks too. Function actions appear as zero in Element.
3. Before each click resample, then send a fresh left SDL mouse down to
   `SelectionWindow::route` with the window ID, current tick in ns and
   (x/2, 540 − y/2) for the 1920 × 1080 item center (x,y). Inspect diagnostics,
   route, management request, confirmed row, editor and next sample.
   Try ordinary buttons before panels, then settings, Help page 2 and close,
   score, 14 and replay. Clear management after 14 to continue the probe.
   For occupied replay appearances restart per slot with mask 15 and selected
   index 2. Toggle rivalsAvailable separately.
4. Trace `src/window_input.cpp` pointer → click → `Selection::click` →
   `src/preview/selection.lua`. Last painted hit wins, including callbacks
   that fail. Only unmatched clicks with no panel can fall through to bars
   (1 open, 2 back). Direct IDs return signed events. Other hits go through
   `sandbox.lua` dispatch and protected invocation. Check actual effects,
   since even a failed dispatch can return Handled after redraw.

## Normal song row

All numeric actions here were present on each song, except conditional 79.
**Failed** means a forwarded center click logged unsupported event, with
no direct client handler or observed option, management or confirmation change.
A dash means no equivalent identified. References are image indices unless
qualified. The mode controls use left/right halves for direction.

| Control and condition | Event | Expected | Handler and observation | Alternative |
| --- | --- | --- | --- | --- |
| Mode, sort | 11, 12 | Cycle key filter and sort | Both failed | — |
| Key configuration | 13 | Edit bindings | Failed | F2 input settings |
| Skin configuration | 14 | Open skin manager | Working, idle click returned Quit with Manage::Skins | F4 when unbound |
| Play, autoplay (op 2 or 3) | 15, 16 | Launch selected song in respective mode | Both failed | Lane 1 or 5 |
| Readme | 17 | Open documentation | Failed, document availability unverified | — |
| Practice (op 2) | 315 | Practice | Unsupported, failed safely | — |
| Replay 1–4 | 19, 316–318 | Request exact slot | Confirmed via replay::button and open, playback unverified | Lane 6 or keyboard 4 cycles occupied slots, 7 launches selection |
| Layout, gauge, speed fix in status strip | 42, 40, 55 | Cycle option | Working, mode 0→1, gauge 0→1, fix 3→4 | START lanes 1/2, 3, 5 |
| Second layout, DP | 43, 54 | Change 2P layout or DP option | Unsupported, both failed | — |
| Favorite song, chart (hover op 2) | 89, 90 | Change favorite state | Both failed | — |
| Ranking | 210 | Open IR | Unsupported, failed | — |
| LN mode | 308 | Cycle LN interpretation | Failed | — |
| Search box | text 30 | Enter query | No act or editing path, box center reached taskbar callback and failed | — |

Text 30 is distinct from number 30 (play count). Network indicators
(op 50 offline seen, 51 online untested) overwrite nominal 89/90 with
a placeholder callback. They are separate from the favorite buttons.
Taskbar, scroll frame and panel backgrounds call an undefined placeholder.
Scroll slider type 1 drag is outside this click audit. Use scratch or navigation keys.

Replay presence uses 197/1197/1200/1203 and selection 1205–1208.
Dim empty buttons remain hits. Empty 19 confirmed on all three songs.
With simulated occupied flags on BME all four independently confirmed.
`WindowLaunch::launchSong` takes the explicit slot, unlike lane 7.
Break on SelectionWindow::open in GDB and print request.slot and
request.action. Occupied runs returned slots 0, 1, 2, 3 respectively
and action −1. Empty explicit requests must fail validation without
manual fallback. Slot validation, replay reads, Decide and playback
were outside this probe. Keep replay launch checks with #191.

For the lane alternatives, WindowInput::navigate consumes lane 6 via
cycleReplay before navigation. It retains 5 or 7 as confirmation while
synthesizing Open (see Stage.MenuActions for navigation). Session setup
uses Key5 for autoplay. Key7 resolves MenuRecords::selectedReplay,
which uses replay::next on the occupancy mask when no slot is selected.
An empty mask leaves slot −1. These alternatives are source traces.

**79 separately.** [Rival selection #133](rivals.md#fixed-selection-133)
uses the original op 51 selector, name text 1 and ±625 branches. Hidden
without rivals, present with simulated availability. Half clicks feed
`SelectionWindow::option` and opponent selection when focused without a
panel. No populated opponent cycle repeated here. START scratch 77
changes the score target separately.

## Modifier panels

Opening timers 21/22/23 follow the matching ops, closing timers 31/32/33
use negated ops. Backgrounds enter from offscreen. Inspect after 300 ms.
Normal destinations still occur underneath. A settled START click at
status 42 no longer changed mode. Do not count underlying IDs again.

| Settled panel | Action or display | Expected and alternative input | Client and observation |
| --- | --- | --- | --- |
| START | refs 42/40/55, 43/54, target texts 201–218 and 3 | Show current options and targets, use START lanes above and scratch | Display only, random center hit failing background callback. DP unavailable |
| SELECT | refs 301–307 | Show assists, lanes 1–7 toggle in order | Display only, judge center hit failing background callback |
| SELECT | 350, 353 | Extra note depth, LN transformation, no equivalent | Hidden on entry, both failed when settled |
| Both | refs 72/78/75, numbers 312/313/12 | BGA, shift, auto timing, duration and offset via lanes 1–7 per selection spec | Display only, no direct act on these fields, key path via panelEvent |
| Both | 330, 331, 341 | Toggle cover, lift and cycle bottom gauge, use original buttons | Working after delay, cover on→off, lift off→on, bottom 0→1 |
| Both | 332, 342 | Hidden cover, automatic speed adjustment, no equivalent | Both failed after delay |
| Both | 400 | Constant speed, SELECT lane 2 | Failed, existing assist uses 302 and lacks 400 index |

Working option clicks go through option → settings::optionEvent →
Editor::remember → showPanel and sandbox indices. The synthetic window
test checks reload for 330, and SelectionTest.LuxeFlatPlayOptions covers
reload after combined edits. No independent restart per other field.

## Popups at the original audit revision

The three normal toolbar callbacks use separate custom on/off timer pairs
and 200 ms transitions. Recheck after 600 ms with no panel.

| Callback or child | Expected | Handler and observed result | Alternative |
| --- | --- | --- | --- |
| settings_open and close | Toggle settings | Partial, flag changes but missing main_state.audio_play aborts before opening timer. No window or close hit | F2 for client settings only |
| Settings flag and on timer, 321–324 | Cycle replay autosave policy per slot | Hidden, no direct mapping, clicks unverified | Manual Result saves 1–4 only |
| Same, 340 | Cycle judge algorithm | Hidden, no direct mapping, click unverified | — |
| Same, slider types 17–19 | Master, keysound and BGM levels | Drag and persistence unverified | See #124 |
| help_open, pages 1–12 and close | Browse help | Partial, timers or page change precede sound error. Open, page 2 text and dismissal observed. Other page clicks untested | — |
| score_detail_open and close | Show score details | Partial, same pre-timer failure as settings, no close hit | — |

Popup backdrop and window placeholder callbacks have no client action.
Mutual exclusion and click blocking during failed opens remain unverified.
These are item and state traces with dummy redraws, without pixel comparison,
physical input, sound output, real history or network access. All three
charts parsed with timing enabled. Metadata-only loading lacked note times
for SongDetails. A saved cursor plus explicit depth also invalidates setup.

## Popup recheck (#192)

The shared sandbox acknowledges `main_state.audio_play` with one true value,
matching the return convention of the pinned `SkinAudioLuaApiExporter.java`.
This acknowledges a request only. Even malformed or unavailable cues do
no path lookup, logging, queuing or playback. Other missing APIs still
report errors. The skin owns the toolbar, windows, pages and close targets.
No client overlay, shortcut, setting or persistence was added.

Repeat the setup above from a fresh normal view on each of the three formats.
Route toolbar, page and close clicks through SelectionWindow. Selection::click
scans painted hits in reverse order in preview/selection.lua. The sandbox
dispatches the skin function and its timer writes drive the next destinations.
Inspect PreviewRenderer output and item bounds, alpha and sprite cells at
0, 50, 100, 199, 200, 250 and 600 ms. Probe Play at (67,610) in skin space
with Selection::click without launching it. Also route a settled click there.

- Settings and Score shield their painted windows, leaving the toolbar
  accessible. Switch both ways and from each to Help. Help shields the
  whole screen, including both toolbar targets. Close Help before switching
  back. All 12 page buttons showed the corresponding text. Each close
  restored ordinary hits. The skin's placeholder callbacks report undefined
  `xxxx` but consume the click. No covered Play click confirmed a chart.
- At opening time zero the transparent window has no hit. During the fade
  the painted bounds apply, including the shrinking coverage on dismissal.
  Outgoing and incoming artwork can crossfade. At 200 ms there was one
  settled window and one close target, or neither after dismissal. There
  was no additional native control or duplicate handler.
- In Score without history, play, clear and fail counts showed zero and
  score digits were absent. Seed SongRecord with EX 42, BP 7, combo 15,
  plays 6, clears 4, counts 20/2/3/4/1/2 and early/late 8/9. The offline
  digits showed these values, two failures, five breaks and twice the
  chart note count for maximum EX. Check the popup coordinates separately
  from the underlying summary. Number 71 uses the player score destination.
  Selection metadata binds numbers 72 and 74 together and clears both
  without details (no digits, number 72 reads zero). Numbers 75–84, 420
  and 423–425 use the record. Play and Result use separate live timing keys.
  Action and image index 72 retain their existing meanings.

| Settled Settings target | Probe | Observed support |
| --- | --- | --- |
| Replay policies 321–324 | Click each original slot | All visible, four unsupported event diagnostics, no policy change |
| Judge algorithm 340 | Click the original selector | Visible, unsupported event diagnostic, no algorithm change |
| Master 17, keysound 18, BGM 19 | Press each knob, move right 180 skin units and release | Original sprites visible at authored positions. No level binding, drag or persistence. Numbers 57–59 and actual volume support remain with [#124](https://github.com/izu-san/septone/issues/124) |

These are isolated software renders and destination traces with simulated
clicks and a synthetic offline record. No pixel parity claim, device input,
sound output, network or user history is involved.

## Follow-up order

1. [#191](https://github.com/izu-san/septone/issues/191) covers 15/16 and
   launch safeguards. [#192](https://github.com/izu-san/septone/issues/192)
   records the popup recheck above.
2. [#193](https://github.com/izu-san/septone/issues/193) covers 13 and 400.
   Preserve the working [#122](https://github.com/izu-san/septone/issues/122)
   entry and the rival correction.
3. For [#123](https://github.com/izu-san/septone/issues/123) verify text 30,
   signed sort 12 and applicable filter 11 against actual reordered launch
   identity and clearing. For [#124](https://github.com/izu-san/septone/issues/124)
   compare original sliders with persisted levels once reachable.

No current feature commitment inferred for documents, favorites, LN mode 308,
hidden cover 332, auto speed adjustment 342, additional chart modifiers, replay policies, judge algorithms, IR, DP or practice.
Keep unsupported hits from activating underlying songs.

## Binding and constant shortcuts (#193)

The audit above records the original failures. On the default selection strip,
the unconditional 69-square key configuration button at (394,996) opens the
existing F2 editor. Both signs of 13 require focused idle selection, even
without a management output. Keep 14 and unbound F4 for skin management.
While editing, pointer input belongs to settings. Enter starts key capture,
F2 cancels capture and Escape returns from the editor to the same selection.

The combined panel owns act/ref 400 at (1375,601), 225 by 45, from 300 ms
on op/timer 23. Require a painted hit and both modifiers still held. Read
and toggle the same Constant flag as SELECT lane 2 and ref 302. Persist
through the existing option path. Add no native selection controls.

For both shortcuts, use the last painted actionable hit after the scene input
delay. Reject stale pre-return events, inactive focus, rival editing and
unsaved course results. See SelectionButtons.ClickForwarding for overlap,
timing, editor priority and reload checks.

## Chart queries (#123)

In a local folder or table level containing only chart rows, left-click
the skin search field or press F3 (unless bound). Type a title or artist,
including Japanese. For example, `#unplayed #scratch #noln sky` finds
unplayed charts with scratches and without holds matching "sky".

| Leading terms | Meaning |
| --- | --- |
| `#unplayed`, `#uncleared` | No completed play, or played without a clear |
| `#failed`, `#assist`, `#lightassist`, `#easy`, `#normal`, `#hard`, `#exhard`, `#fc`, `#perfect`, `#max` | Exact best lamp |
| `#scratch`, `#noscratch` | Require or exclude scratch notes |
| `#ln`, `#noln` | Require or exclude long notes including scratch holds |
| `#bpmchange`, `#nobpmchange` | Require or exclude changes in positive BPM |

Separate terms with ASCII spaces. The last record choice wins, as does the
last choice for each feature. The first unrecognized word starts the literal
substring. Prefix a reserved word or backslash with a backslash to search for
it literally. The 128-byte UTF-8 query matches the list title, decoded title
with subtitle or artist with subartist. ASCII case is ignored. No Unicode
normalization is applied.

Left and Right preview the sort. Enter applies the draft, Escape cancels,
Delete restores all rows in source order and Backspace removes one code point.
Composition owns editing keys until committed or cancelled. Empty results or
read errors keep the previous view and the editable draft. Type to continue.
Escape can also cancel a running search. Leaving the list drops the query.
Returning from play keeps the view until the next apply.

Use the same latest competitive rules and completed plays as the selection
record. A failed play with zero EX counts as played. Decode with seed zero.
Unknowns fail dependent filters and sort last. Missing charts can still
match list titles. A history read error blocks history-dependent queries.

Outside editing, each split sort click reapplies the current filters.
For up to 512 rows, consecutive sort clicks reuse the same records for at
most 15 seconds. Editing, leaving the list or returning from play invalidates
them. Sort failures restore the applied view and show a brief field message. Stable
keys in sprite order are name, artist, main BPM, duration in seconds, chart
level, lamp, best EX and best BP. Only EX is descending. Ties retain source
order. The initial artwork stays unchanged for source order. The first forward
step selects name and the first backward step selects BP. Keep the highlighted
source occurrence if included, otherwise focus the first match. Persist the
original cursor identity. Confirmation uses the visible row's path and digest.

### Ownership and verification

Luxe_Flat default_search owns the window and text 30. The hover rectangle
is a separate destination. Register search in paint order on chart lists.
Use only text 30 for the draft, composition, caret, brief status and applied
query. The default_modechange split button owns action and index 12. Mode
11 is a key-mode selector. No native controls, fallback fields or notices.
If text 30 is absent or hidden, disable or cancel editing. Split sorting
still works and releases input on failure.

WindowInput routes focused events to QueryEditor. One worker reads copied
ChartEntry values through MenuRecords and returns source indices. The editor
blocks navigation, drops cancelled results and joins on shutdown. The trusted
navigation module retains the source rows and maps visible indices to them.
Exercise delayed hits, composition, empty recovery, duplicate identities,
order and confirmation in QueryTest and repeat with the original skin.
