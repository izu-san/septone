# Shared skin evaluation

For [#63](https://github.com/izu-san/septone/issues/63), compare the seven-key route against beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30. Scope is the shared runtime for supported destinations. Scene-specific widgets, full art coverage, audio and input mappings belong to #64–66.

* Use an explicit nonnegative scene clock in microseconds. MainStatePropertyLuaApiExporter exposes microsecond starts and Long.MIN_VALUE for off, elapsed -1 when off. Start panel ON timers on entry only, stop on exit. Restrict writes and scripted events per SkinPropertyMapper. Evaluate per skin instance on its owner thread. Use live option indices, row state, play and result scores. Distinguish unavailable known scores (Integer.MIN_VALUE), valid zero and unknown number (0). Inventory used interfaces and identify remaining unsupported calls with source context.
* Apply SkinObject to supported Lua and relaxed Decide JSON art. Subtract timer start in whole milliseconds, inherit omitted fields, hide before first and after inclusive last for loop -1, wrap at end for loop 0 or interior, hold for loop equal to end. Compare position, size, opacity, acceleration and offsets. Test before, at and after boundaries. Use inclusive animated click bounds, frontmost eligible image and direction by click type. Dispatch custom events once per click with bounded recursion. Keep existing native lane, graph and score overlays.
* Compare deterministic self-authored scene samples following #62. Reload a changed time without rebuilding. Exercise original entries in a read-only isolated mount, verify failure leaves files intact, report gaps and aggregate observations only. Never execute JSON as code or expand filesystem access. No JVM dependency.

## Boundary contract

Reject negative scene clocks. Check off before arithmetic, then truncate clock and start separately to milliseconds. Sample 999/1000 us and starts ±1 us. For nonnegative loop and zero end hold the final frame. For positive end, wrap only if loop < end. Hold from end when equal. For loop > positive end use the first frame past end (SkinObject.getRate fallback until loop), then Java remainder with the negative divisor. Loop -1 includes even a zero end at 0 ms only. Last duplicate keyframe wins. Off-panel 31–33 start when leaving and stop when reopening. Reset 11 on row change. Start 1 at the input gate, 2 on fade, 40 on READY and 41 on song start. Inventory other IDs separately as gaps.

Use -2147483648 for absent current EX 101, current BP 177 and prior BP 176. Prior EX 170 defaults to zero in Lua. Preserve existing omission of absent prior digits. IntegerPropertyFactory also uses the unset sentinel for unavailable notes 74, max combo 75 and gauge 107/407. Unknown numbers return zero. Reject dispatch at depth 17 (root depth 1) with a contextual error, unwind that chain and retain completed effects. Check the original tree listing and hashes around failed load. Report revision, fixtures, samples and unsupported entries in this document. Evaluate selection layers, Decide background, play and result decorations and supported digits. JSON digits are outside this background subset. Other objects are inventory only.

Use timer_is_off for sentinel identity even when a future start yields negative elapsed time. Hide negative destination milliseconds. Lua elapsed divides the signed microsecond difference toward zero. Keep diagnostic paths and lines local, publish only aggregate categories.
timer_elapsed uses microseconds, timer_elapsed_ms uses milliseconds, both can legitimately be -1 for an active future timer. Publish scene and API categories only.

## Default configuration inventory

Collect distinct IDs after the second Lua pass, before filtering destinations. Group numeric references by field. Scan the Decide data separately. Counts are definitions, including hidden objects, and exclude other customization choices. Function-valued actions occur in selection and result. No custom event definitions were present in these passes. Selection registered six custom timers (10002–10007). Course result loaded through the configuration pass only and is outside single-song playback.

| Scene | Field | IDs |
| --- | --- | --- |
| Selection (784) | destination timer | 11, 21…23, 31…33, 10000…10004, 10006, 10008…10013 |
| Selection (784) | destination op | -1208…-1205, -1203, -1200, -1197, -625, -197, -23…-21, 1…3, 21…23, 50…51, 160…164, 181…184, 190…193, 197, 200…207, 625, 901…906, 909…910, 1003…1007, 1010…1017, 1030, 1160…1161, 1197, 1200, 1203, 1205…1208 |
| Selection (784) | image ref | 12, 89…90, 308, 321…324, 330…332, 340…342, 350, 353, 370…371, 400 |
| Selection (784) | image act | 12…17, 19, 79, 89…90, 210, 308, 315…318, 321…324, 330…332, 340…342, 350, 353, 400 |
| Selection (784) | imageset ref | 11, 40, 42…43, 54…55, 72, 75, 78, 301…307 |
| Selection (784) | imageset act | 11, 40, 42…43, 54…55 |
| Selection (784) | value ref | 12, 17…19, 21…31, 57…59, 71…72, 74…84, 90…92, 102…103, 179…180, 227, 271, 300, 312…313, 333, 350…353, 360, 362, 364, 368, 380…384, 420, 423…425, 1163…1164 |
| Selection (784) | text ref | 1, 3, 12…13, 16, 30, 120…124, 150…154, 201…218, 1000, 1020 |
| Play (409) | destination timer | 2…3, 40, 42, 44, 46, 48, 50…57, 70…77, 100…107, 140, 143 |
| Play (409) | destination op | -290, -33, 33, 40…41, 80…81, 150…155, 161, 177, 180…184, 194…195, 200…207, 280…283, 289…290, 900…901, 903…904, 942, 1242…1243 |
| Play (409) | destination offset | 1, 3…4, 30 |
| Play (409) | image timer | 48, 50…57, 60…67, 70…77, 80…87 |
| Play (409) | image ref | 75 |
| Play (409) | imageset ref | 449…456, 500…507, 510…517 |
| Play (409) | value ref | 12, 14, 90…91, 96, 107, 110…113, 152…153, 160, 163…164, 310…314, 423…426, 1317, 1321, 1325 |
| Play (409) | text ref | 10…15 |
| Result (588) | destination timer | 2, 172…174 |
| Result (588) | destination op | -1204, -1201, -1198, -293…-289, -283…-280, -198, -173, -33, 33, 90…91, 150…155, 160…164, 173, 180…184, 196…198, 280…283, 289, 300…307, 320…327, 330, 332, 335, 920…921, 926, 931, 951, 1160…1161, 1196…1204 |
| Result (588) | image ref | 90, 370…371, 390…399 |
| Result (588) | image act | 19, 90, 316…318 |
| Result (588) | imageset ref | 40, 42…43, 54, 308, 449…456, 459…466 |
| Result (588) | value ref | 21…25, 74…75, 90…92, 96, 101…103, 107, 110…114, 151, 153, 170, 172, 176…180, 182, 368, 372…377, 380…399, 420, 423…425, 1163…1164 |
| Result (588) | text ref | 1, 12, 14, 16, 1010, 1020 |
| Course result (222) | destination timer | 2 |
| Course result (222) | destination op | -1204, -1201, -1198, -198, -33, 33, 90…91, 160…164, 196…198, 300…307, 330, 332, 920…921, 926, 931, 1160…1161, 1196…1204 |
| Course result (222) | image ref | 370…371 |
| Course result (222) | image act | 19, 316…318 |
| Course result (222) | imageset ref | 40, 42…43, 54 |
| Course result (222) | value ref | 21…25, 74…75, 101…103, 107, 110…114, 170, 172, 176…178, 420, 423…425 |
| Course result (222) | text ref | 12, 14, 150…154, 1010 |
| Decide | timer | 1, 2 |
| Decide | op | 150…155 |
| Decide | ref | 12…14, 45…49, 1003 |

## Compared behavior and limits

The [paired probe](../../tests/reference/README.md#skin-object-trace) matched all 40 geometry and alpha samples and 48 click samples. The local probe compiled SkinObject.java from the pinned commit with available prebuilt support classes and GDX. Only SkinObject was rebuilt. Source checks used TimerProperty, MainStatePropertyLuaApiExporter, IntegerPropertyFactory, MusicSelector, CustomTimer, CustomEvent, LaneRenderer and MusicResult. Deterministic CTest checks use these same rules.

* SelectionTest.SkinClock, EventBounds and TimerAndEventLimits exercise selection, option index 42, timers, event recursion, intervals and moving hit bounds. Image indices 40, 42, 55, 72, 75, 78, 301–307, 330 and 331 use options independently of numbers 12 and 310–313. Direct bindings 330 and 331 persist host changes on clicks. Although SkinPropertyMapper.isEventRunnableBySkin allows native events, scripted dispatch stays local to prevent implicit writes to saved options. Other native event actions report unsupported IDs. Lua functions and registered custom events run inside the skin VM.
* SelectionTest.DecideReload edits the scene time from 30 to 40 ms and evaluates background tint against timer 1. Stage.SkinTimesAndCancel covers the scene controller. Other Decide art, arbitrary JSON dialects and text remain outside the reader.
* SelectionTest.PlayState checks timers 40/41, offsets 3/4, EX, combo and gauge. ResultValuesUsePreviousBestAndCurrentScores checks digit placement. State includes total notes, peak combo, gauge tenths and result clear/fail. Play timer 41 follows the first active audio snapshot. Speed and duration use configured values. Result graph timers start at zero. Detailed lane, judgment, rank, graph and post-score animation still need scene-specific work.
* Other inventory entries are not certified. Unsupported option predicates default false, unmapped number/index calls return zero and missing text returns empty. Unimplemented API fields such as audio playback and key polling are diagnosed locally with the script source. Stage decorations use opacity only, with a separate RGB multiply pass for the opaque Decide background. RGB modulation of transparent stage layers, rotation, clipping, alternate layouts, scene-specific sprites, audio and full screen equivalence remain unverified. Diagnostics and skin data stay local.

LocalSkin and Stage.LocalPlayback exercised read-only originals with SDL dummy video and offscreen Cairo, one chart each for BMS, BME and BML, seed 42, layout 2 and simulated time. The course-result rejection left the tree listing, file hashes, modes and modification times unchanged. No physical devices or host display were used.

## Shared rendering audit (#83)

Use [the isolated probes](../../tests/reference/frames/README.md#shared-rendering-probe-83) with beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30. This section supersedes the #63 rendering limits above for shared primitives. The default configuration is the first choice in each property list. The client has no alternate skin customization selector. PanelOptions additionally covers every supported mode, gauge, shift, speed fix and assist mask, both timing choices, BGA choices, lift and cover toggles, and numeric limits over 152 panel samples. These are individual option checks, not the Cartesian product. Navigation covers the three panels, folder and song changes, panel release and re-entry.

### Declarations and execution

The numeric inventory above lists the top-level references. The recursive trace includes nested declarations before filtering and distinguishes declared callbacks, calls, active timers, writes and native dispatches. Count each destination occurrence once. Special entries include built-in and unmatched aliases.

| Scene and owner | Declared destinations | Script execution and remaining bindings |
| --- | --- | --- |
| Selection #84 | 784 including 425 images, 179 texts, 136 numbers, 21 sets, 10 sliders, 3 graphs, one each of list, judgment graph and BPM graph, 12 special | Draw, number and timer callbacks ran. Direct clicks reached 42 and 331. Function actions are registered. Song metadata, calendar, history, panel-specific indices, row labels and background media belong here. |
| Decide #85 | 44 including 33 images, 6 numbers, 4 texts and one special | Data only. The scene currently binds its background. Resolve the other aliases, conditions, letters and selected-chart fields here. |
| Play #65 | 409 including 277 images, 37 numbers, 36 sets, 23 texts, 22 special, 5 BGA, 3 sliders and one each of note, two cover types, gauge, judgment and graph | Draw callbacks ran for bound decorations. Nested BPM, group, stop and time predicates, number and text callbacks belong to the lane and HUD bindings. |
| Result #65 | 588 including 347 images, 120 graphs, 90 numbers, 17 texts, 4 special, 3 sets, 3 judgment graphs, 2 gauge graphs, one timing distribution and one slider | Draw, action, graph, text and number callbacks are declared. The current scene binds decorations and a prior/current score subset. Supply graph data, ranks, lamps, timers and retry widgets here. |

Selection uses native row and panel clocks 11, 21–23 and 31–33. Script writes reached 10000–10004 and 10006. Of the six custom declarations 10002–10007, 10007 had an active function, while the others were passive. No write reached 10005 or 10008–10013. The latter six stayed off under #84. No custom event definitions occurred. The click tests distinguish direct client actions from script callbacks. No rotated clickable image was found. SkinObject.mousePressed uses the inclusive animated rectangle even when the art rotates. The synthetic hit test checks both boundaries and frontmost priority.

The following IDs were observed at the Lua API boundary, independent of destination field declarations. Unavailable scene data is excluded from claims of shared-renderer parity.

* Selection used native indices 42 and 301–307, options 2 and 21, the scene clock and timer reads/writes. Scores 71 and 76 returned live values or the unset sentinel. References 74 and 283–284 were unset. Unavailable calls included numbers 90–92, 271, 368 and 380–384, options 3, 51 and 180, indices 43, 54 and 350–353 and strings 3 and 201–219. Image sets 11, 43 and 54 still need scene indices. Numeric destinations additionally request date/time, counts and record data listed in the inventory.
* Play read native offset 4 and option 41. Number 96, options 32, 33, 161 and 1080 and string 1002 need scene data. Result used the select state and unset prior BP 176. Its missing calls include number 425, options 51, 160–163, 280–283 and 289–290 and strings 1001–1002. For 170 see SkinProperty.java:412 and IntegerPropertyFactory.java:230,624–630. Lua uses zero for absent prior EX. Missing prior digit art stays omitted.
* Native setup and sample evaluations on the route emitted 5,741 path-backed sprite occurrences including 656 additive layers. The 1,213 emitted selection labels resolved a font path. No unsupported-call or blend diagnostic occurred. The only unresolved image key was the selection movie wildcard. It contains ten MP4 choices and had no matching background dispatch in the 43 upstream selection samples. Its media lifecycle remains under #84. The Decide background is supplied by the scene outside the Lua path count.

### Shared pixel and trace contract

MainController clears to opaque black. SkinObject interpolates degrees and truncates toward zero. Apply offset rotation, keypad pivots (0 defaults to 5) and screen-space clip offsets. A nonpositive clip disables clipping. If a chronological neighbor lacks a clip, hold the current one. Draw bars and panel destinations at their declared positions. A row image and its text have separate tint.

JsonSkinObjectLoader partitions row-major cells. SkinSourceImage and SkinSourceImageSet use elapsed whole milliseconds, returning the first frame for off or future timers. Ten-cell banks use padding, eleven-cell banks force blank cells and signed 24-cell banks use separate positive and negative halves. The tests cover sign, spacing, unset scores, timer restart and edits without rebuilding.

Both backends use straight-alpha PNG sources. The reference filter uses the center alpha with premultiplied neighbors, including neighboring cells. Glyphs use cap height, first bearing and final ink extent, automatic hinting and rounded pixel geometry. The paired synthetic probe matched all five full 2560×1440 GL backbuffers within the two-byte RGB tolerance and all five object traces. The reference included normal, additive, multiply and inverse-destination layers, clipping, mirroring, positive and negative rotation, both sampling modes and three overflow modes. Mode 3 matched additive after a flush. The original entries use only default, 1 and 2. None required a shared fallback.

Outside the M5 entries, mode 3 logs a warning. Skin.java changes the blend equation around setBlendFunction, then restores addition before drawing. The switch can therefore subtract the preceding pending batch. Moving the probe's second mode 3 tile directly after the last label changed 2,068 pixels per frame inside that label in GL. Septone does not simulate incidental GPU flushes.

### Isolating the shared draw path

Compare the four original entries against beatoraja `e58f5f889784d3efd5891bb98b1e1615f5faed30` at 2560×1440 using the #82 groups, clocks and inputs. The [second pass](../../tests/reference/frames/README.md#isolating-shared-layers) retains common sprites, titles, digit runs, the built-in black fill and corresponding Decide and result aliases. It suppresses scene overlays and unmatched layers in both engines. It keeps each side's own geometry, art, clocks, order and blend state. There were zero pixels with any RGB channel differing by more than two on all 43 selection, 17 Decide, 25 play and 24 result comparisons. Five scene changes cannot be compared as the same scene.

This check exposed four causes before it passed.

* The native fixture started callbacks at zero during folder setup. Pinned Frames.setup enters the track folder before the first render. In groups starting at 999 ms, the cursor timer therefore ran 999 ms too early on the native side. Root navigation also starts bar timer 11 on its first sample. Initializing the folder and bar time separately removed 58 box and all 70 color differences. The delayed-start regression runs two successive sessions with different first ticks.
* A resolved font path did not prove FreeType could read it. The original title and rows use text-format BMFont pages. The isolated selection pass initially differed on 27 frames, including 30,134 pixels at song-999. Use the declared font size, padding, cap height, bearings and page order. SkinTextBitmap.drawRuns uses the filter dimensions of the last page, including a smaller appended page. Replaying with the actual pages exposed the effect of overlapping glyphs from different batches. The renderer diagnoses invalid pages and missing glyphs and falls back to the system face for the line. No such diagnostic occurred on the route. Packed, binary and distance-field fonts are outside this test.
* The trace rounds channel values but packed sprite colors truncate before dropping the low alpha bit. This accounted for the remaining 324 cursor pixels at settle-1600.
* Comparing score aliases exposed 4,119 different pixels at failed-500 and 4,376 at loop-300. SkinNumber draws the eleventh cell for unused positions. Keeping those cells removed the isolated differences. The 160 native result cells correspond to 40 upstream score objects in the same-scene samples.

### Integrated differences

The [unfiltered regional counts](../../tests/reference/frames/regions83.txt) include every layer. Differing pixels fell from 235,862,346 to 143,665,565. Selection went from 69.13% to 15.27%, Decide from 14.96% to 7.18%, play from 59.78% to 58.84% and result from 60.99% to 60.49%. Pixel differences remain on 40/43, 10/19, 25/25 and 18/27 frames respectively. All 114 object comparisons still differ. Full-scene sign-off remains blocked in #74.

The field audit classifies all 145 changed selection occurrences. There are 92 numbers with box, value and cell differences. The reference stores one value and all slots at the origin. Septone emits individual occupied cells. Comparing each slot after applying the alignment verifies its cell, tint and box. Another 15 changes encode the same black fill as a 1×1 source or full texture. The other 38 are empty target labels for indices 201–219 in #84. No common object changed relative order. The sole changed Decide occurrence at skip-1202 matches an outgoing background against the incoming play background by name. The other transitions are cancel-1202, exit-2001, retry-1502 and reroll-1502.

The table accounts for unmatched occurrences on the 109 same-scene samples. Count transparent upstream dispatches first, then multi-cell numbers, nonempty values, unspecified sources and remaining images. These categories describe trace records. A record need not contribute a pixel.

| Owner | Upstream only | Native only |
| --- | --- | --- |
| Selection #84 | 192 transparent, 949 multi-cell numbers, 122 values, 129 search and scroll objects, 213 images for song details, stage art and network state | 1,440 bar and lamp children, 941 control rectangles, 182 additional digit cells, 43 movie placeholders, 18 folder fields, 55 chart, favorite and speed-fix indicators |
| Decide #85 | 241 transparent, 9 multi-cell numbers, 7 values and 143 images including 17 background aliases | 17 background aliases |
| Play #65 | 228 transparent, 591 multi-cell numbers, 53 values, 286 special objects and 1,337 images for lanes, HUD and effects | 200 lane rectangles |
| Result #65 | 431 transparent, 748 multi-cell numbers, 60 values, 648 special objects and 1,616 images for scores, graphs and effects | 160 score cells |

The two Decide transitions add 97 missing and one extra occurrence. The three result transitions add 115 missing and 39 extra. Scene owners must verify the full composite after supplying the omitted bindings. The isolated comparison cannot certify primitives absent on one side, nested row layout or interactions with excluded layers.

The only higher mismatch count is failed-500 (+433). In an isolated build of base 6d9f67a, set Cairo nearest filtering on the first N skin PNG paint calls of each frame and replay group 11. For N from 0 through 4 the counts were 3,648,961, 3,649,634, 3,649,634, 3,649,627 and 3,649,402. Further cells did not change the count. The background accounts for the increase. The shared sampler ends at 3,649,394. Keep nearest for unfiltered art and revisit this frame with the missing full-screen layers in #65.

Stage.StalledRendererPreservesMixAndJudgment holds an offscreen frame during snapshot publication, simulated mixing and a timestamped judgment. It checks no physical device or window presenter. The full route is a comparison of snapshots and excludes continuous media playback.

## Selection backbuffer and live rows (#84)

The paired run uses the original packs at 2560×1440, beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30 and the [#82 route](../../tests/reference/frames/README.md). The two indexed charts are decoded separately from the eight-tap fixture and its retitled variant, in snapshot order. Both are fresh in the disposable database. The two folder paths correspond to the ContainerBar objects in Frames.setup. The clock, empty history and inputs are unchanged. Real tables use their own paths, digests and history. They do not contain index insertion timestamps.

Across 43 selection pairs, 24,209,571 pixels exceeded the RGB tolerance of two on 52c6b79. The revised run has zero such pixels in every region, including song-999 and all three panels at 1301 ms. [Regional counts](../../tests/reference/frames/regions84.txt) include the other three scenes, whose totals are unchanged. This only establishes the visible result for the sampled route.

The selection trace now records each prepared destination at the same boundary as Skin.drawObject. All 43 ordered traces match by occurrence, including transparent objects, numeric values before truncation, all digit cells, regions and RGBA. The existing half-design-unit tolerance applies only to box components. The original primitive log is retained separately. Comparing the reference dispatch list directly to that log once produced 244 missing, 4,154 extra and 1,210 changed occurrences. A number can issue several digit draws and the song list issues its own child draws. The primitive audit still checks placement and tint of 1,075 numbers. No pixel mask or reference data is used to generate native records.

The [supplemental comparison](../../tests/reference/frames/supplemental84.txt) adds 31 pairs under the same rules, all matching. The cases cover real TableBar and HashBar navigation, available and absent songs, an overflowing multilingual label, quick reversal across the wrap point, cancellation, the three panel switches, signed offsets, late artwork, reentry with a completed score and switching back from an unplayed song. A second chart has a normal long note and a tempo change. Its lead-in affects analyzed density and graph coordinates while its indexed duration stays unchanged. The native graph uses the destination size at the active viewport. The aggregate comparison covers 74 selection pairs. The other 71 frames in the original route belong to the Decide, play and result comparisons.

### Live selection

Each VM owns its cursor and hit regions. The window thread polls at most one asynchronous read each for the selected chart, surrounding bars and player totals. Requests own their inputs. The selection drops superseded full records, retains only visible neighbor summaries keyed by path and digest and invalidates reads on result return. Future destruction joins outstanding work. The frame retains shared ownership of evaluated images. No input or audio thread waits for metadata. Decode a bounded PNG, BMP or JPEG stage file under the chart directory. Use the skin's absent-art branch when unavailable. Display the note graph after 350 ms and retain loaded index state for revisited fixture rows. The level, note count, tempo, rank and artist come from chart data. Option labels follow the [local target selection](rivals.md#fixed-selection-133), initially MAX. Setup and recoverable errors stay in the client. Hover uses the same window-to-skin transform as clicks. It starts inactive and clears on window leave to avoid a stuck highlight. It relies on delivered events without polling the desktop pointer.

The level graph collects completed chart summaries by path and digest. It has zero count and no segments until ready. Returning from play invalidates the aggregates with the same generation as the row summaries. Missing status stays in the client title. Skin text uses the indexed title. Value callbacks run in destination order so the lamp predicate preceding a score callback sees the prior callback state. An unavailable score suppresses the lamp image even on that first frame.

New attempts store maximum combo, non-PG early and late counts and elapsed whole seconds to the last judged note in an optional attempt_timing table. It shares the attempt transaction and duplicate-ID check. The v1 attempts layout is unchanged. An orphan timing row with a matching ID is treated as a conflict. The transaction rolls back without replacing either record. The first best EX attempt under the current chart and rules supplies the judgment and timing breakdown, including Empty and BAD plus Miss combo breaks. The selection takes the highest known combo independently. Unknown legacy timing and incomplete playtime totals stay blank. Native tests cover legacy reads, conflicting retries, asynchronous chart changes, result invalidation, cursor restoration, hit regions and media fallback. The paired reentry is a seeded selection snapshot. The comparison does not simulate an entire gameplay session or import a customized beatoraja player profile.
