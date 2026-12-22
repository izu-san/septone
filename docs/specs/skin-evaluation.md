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

Collect distinct IDs after the second Lua pass, before filtering destinations. Group numeric references by field. Scan the Decide data separately. Counts are definitions, including hidden objects, and exclude other customization choices. Function-valued actions occur in selection and result. No custom event definitions were present in these passes. Selection registered six active custom timers (10002–10007). Course result loaded through the configuration pass only and is outside single-song playback.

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

## Shared sprite rendering (#83, partial)

Use the [frame route](../../tests/reference/frames/README.md) at 2560×1440 and the same pinned upstream revision. MainController clears to opaque black before scene drawing. SkinObject interpolates angles in degrees, truncates toward zero and rotates counterclockwise about a keypad anchor (0 defaults to 5). Clip rectangles follow offsets in screen space. SkinObject.mousePressed still tests the inclusive unrotated rectangle. Selection paints text at its emitted layer. The native song list and panel passes still determine when rows and panels are emitted.

JsonSkinObjectLoader partitions cells in row-major order. SkinSourceImage and SkinSourceImageSet select a frame from elapsed whole milliseconds within a cycle. Off and future timers select the first frame. Selection handles grouped images, image sets and 24-cell signed digit banks with separate positive and negative halves. The synthetic SpriteCellsAndSignedDigits case checks panel restart, wrap, sign, spacing and absent scores. The pulse fixture checks the black clear and an edited version checks overlapping tint, alpha, addition, rotation and animated clipping. The Decide fixture checks clipping and tint. Stage.StalledRendererPreservesMixAndJudgment holds an offscreen frame while the producer publishes another snapshot, mixes a simulated keysound and judges a timestamped edge.

On the #82 route, differing pixels fell from 235,862,346 to 161,731,208. Selection went from 69.13% to 26.67%, Decide from 14.96% to 7.18%, play from 59.78% to 58.84% and result from 60.99% to 60.49%. One failure-result sample at 500 ms gained 441 differing pixels. 96 frames still exceed RGB tolerance. All 114 retain metadata differences, including five transitions. Keep the original baseline for comparison.

The default inventory above remains incomplete for customization options. Keep #83 open for callback and binding coverage, font shaping and overflow parity, atlas boundaries, negative dimensions, fractional rasterization, shader filtering and blend equivalence (including translucent multiply and modes 3 and 9). The current backends approximate filtered scaling and multiply. The result score subset remains separate. Track selection data and bar ordering in #84, Decide aliases and artwork in #85 and lane, graph and result widgets in #65. These mismatches block #74.
