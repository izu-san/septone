# Compatibility baseline

For existing features, follow observable behavior in Beatoraja e58f5f88 and the loaded skins. No new client-specific commands or rules. Preserve device setup, calibration, profile and score storage. Use independent C++ implementations, explicit clocks, bounded validation and existing isolation. Unsupported modes must not silently substitute another rule.

* MusicDecide, BMSPlayer and MusicResult use their own skin input, scene, load, ready and fade times in milliseconds. Read the installed headers and pass validated values to the main thread before advancing. Use held white keys or Enter after Decide input opens. Cancel through its fade. Preload waits on START or SELECT and one second grace. READY runs to completion. Use last note plus five seconds for normal play. Honor result timeout, Enter and Escape through fade, graph on 6, held 5 or 7 at fade completion, reset the random seed without excluding repeats. Keep single-song mode.
* MusicSelectKeyProperty and MusicSelectInputProcessor define panel actions. Remove custom H history and score retry commands, preserve saved records and error reporting. Keep F2/F3 device setup. Restore supported reference layout and gauge options with their real indices and key actions. Use skin state for option values and elapsed times. Follow LaneRenderer for BPM and STOP aware scroll, fixed speed, cover and lift, including adjustments.
* Treat a scratch reversal as directional release and attack in key order for ordinary LN per JudgeManager. Keep input timestamps and mixer separation. Do not add alternate scoring rules. Exercise synthetic boundary traces and unmodified skins, charts and isolated virtual controller. No physical input.

Without a held system button, advance automatically when media, load and grace conditions are satisfied. Accept timing fields from 0 through signed 32-bit milliseconds and reject malformed values. Interpret omitted JSON time fields as zero. Held Decide input is level-triggered. Retry 7 retains eligible placements and 5 draws again. Reject unsupported saved indices. Support nonempty charts including [charge notes](charge.md). The direction that started an ordinary scratch hold owns its release, including when the other direction is pressed in the same update. Survival gauges stop on failure. See [autoplay](autoplay.md) for automatic judgments. Replay remains separate. The dedicated Practice mode is outside the compatibility target.

## Evidence and coverage

The reference definitions are MusicSelectKeyProperty, MusicSelectInputProcessor and EventFactory for direction and option counts, MusicDecide, BMSPlayer and MusicResult for timers and retries, LaneRenderer and ControlInputProcessor for scroll and speed, LaneShuffleModifier and Randomizer for placement, JudgeProperty and JudgeManager for windows and scratch ownership. The implementation uses source observations and self-authored fixtures. No upstream runtime or assets are bundled.

The layout selector uses IDs 0 through 9. The standard lane shuffle uses Java Random bounded draws. Per-note placement respects occupied LN lanes. See the [placement comparison](../../tests/reference/README.md#placement-and-retry-70) for the bounded trace coverage. MusicResult preserves the seed on 7 only when score updates are enabled. The Randomizer and LaneShuffleModifier assist levels disable updates for modes 5 through 9. Custom windows, effective CONSTANT and effective LEGACY also disable updates. BMSPlayer checks the held state of START and SELECT during failure close. A single held button retries directly, with a fresh seed on START or when assisted. The score store partitions assisted records from standard results. Fresh profiles start with Assist Easy as in PlayerConfig. Old settings keep their previous default Normal gauge.

The [M5 verification matrix](m5-verification.md) records the integrated results for the installed Luxe_Flat and WMII_FHD scenes. See [skin evaluation](skin-evaluation.md), the [stage contract](wmii.md) and [scene sounds](scene-sounds.md) for the supported paths. The comparisons sample fixed states. They do not cover arbitrary Lua, every assist combination or every timing adjustment. Single-song seven-key play is the current chart boundary. The loader does not provide full Beatoraja format support.

## Seven-key comparison inventory

[Issue #62](https://github.com/izu-san/septone/issues/62) tracks the comparison method. Use [the paired tap traces](../../tests/reference/README.md) and the following checklist for the #40 route after PR #60. Class names refer to `src/bms/player/beatoraja` at the revision pinned with the traces. Numeric IDs belong to separate SkinProperty timer, button and number namespaces. Named tests are CTest filters for existing coverage, sometimes only a baseline for the adjacent gap. LocalSkin.* and Stage.LocalPlayback are local opt-ins requiring private files. Planned checks require new evidence. Record the revision, fixture, clock, seed, options, first differing event and remaining gaps per issue. Keep real-file results aggregate.

| Observable | Reference classes | Check and remaining work | Owner |
| --- | --- | --- | --- |
| Scratch up/down, white open, 1 play, 2/4 close, restore row | MusicSelectKeyProperty.BEAT_7K, MusicSelectInputProcessor | SelectionTest.ConfirmAndRestore, LocalSkin.SpTables. Check held repeat across folders | #64 |
| START, SELECT, both open panels 1–3 and consume menu keys | MusicSelectInputProcessor, EventFactory | Profile.NineButtonRoute, LocalSkin.LuxeFlat. Check release across confirm and reconnect | #40, #64 |
| Decide held white or Enter after input, Escape or both cancel, scene and fade in ms | MusicDecide, SkinProperty timers 1/2 | Stage.SkinTimesAndCancel, Stage.HeldSelectionConfirmationOnlySkipsDecide. Compare exact threshold frames | #64 |
| Media and loadstart + loadend, START/SELECT grace 1000 ms, READY, last note + 5000 ms | BMSPlayer, SkinProperty timers 40/41 | Stage.PreparationAndResultHolds, Stage.SceneAndResultTiming. Check loaded skin transitions | #40, #65 |
| Press, release, scratch reversal, adjustment chords during play | KeyInputProccessor, JudgeManager, ControlInputProcessor | Controller.OrdinaryScratchReleaseOnReversal, Profile.ControllerBoundariesAndLiveAdjustment. Compare simultaneous edges | #40, #69 |
| Speed fix button 55, values 0–4 off/start/max/main/min BPM, numbers 310/311, green number, STOP | PlayConfig, LaneRenderer | Play.TempoAndStop. Compare scroll positions and displayed speed | #42 |
| Cover button 330, lift and white number, START double tap | ControlInputProcessor, LaneRenderer | Profile.PersistPlayOptions. Compare adjustment steps and clamping | #43 |
| Timing button 74, panel 3 keys 3/5/7 auto/down/up, duration 4/6, BGA button 72 | MusicSelectKeyProperty, EventFactory, BMSPlayer | Stage.LiveChartRules. Check auto adjustment, display offset and BGA separately | #44, #64 |
| Gauge button 40, values 0–5 Assist Easy/Easy/Normal/Hard/Ex Hard/Hazard, shift button 78 | AbstractGrooveGauge, PlayerConfig | Profile.FreshAndLegacyGauge, Scoring.Shift. Check retained values on retry | #41, #69 |
| Layout button 42, values 0–9 identity/mirror/random/rotate/S-random/spiral/H-random/all scratch/random EX/S-random EX | Random.OPTION_GENERAL, LaneShuffleModifier, Randomizer | Reference.SevenKeyTaps, Play.PlacementModes. Reference.Layouts compares all ten modes across branches | #70 |
| Panel 2 buttons 301–307 expanded judge, constant, judge area, legacy, mark, BPM guide, no mine | EventFactory, PatternModifier, BMSPlayer | Stage.CustomJudgeAndLegacy, Play.AssistedPlacement. Check actual effects and visibility | #70 |
| Lua/JSON timers, events, text, option visibility and animation | SkinProperty, EventFactory, BooleanPropertyFactory, IntegerPropertyFactory | SelectionTest.SeparatePassesAndDefaultOptions. Compare timer start, interpolation and hidden objects | #63 |
| Live EX 101, combo 104, gauge 107/407, notes and judgments | IntegerPropertyFactory, LaneRenderer | Stage.Composition. Compare native dynamic rendering with skin objects | #65 |
| Result graph 6, input gate, rank, scene and fade, timers 150–152, EX 101/170 and misses 177/176 current/prior | MusicResult, ResultKeyProperty, IntegerPropertyFactory | Stage.ResultInputGateAndSimultaneousGraph, SelectionTest.ResultValuesUsePreviousBestAndCurrentScores. Compare graph and update animation | #65 |
| Selection, option, Decide and clear/fail sounds | SystemSoundManager, MusicDecide, MusicResult | [Scene sounds](scene-sounds.md). Check scene boundaries, PCM, cancellation and retries | #66 |
| Rank, TOTAL, key/scratch windows, combo, EX, BP, gauge and lamp | BMSPlayerRule, JudgeProperty, ScoreData, GrooveGauge, BMSPlayer | Reference.SevenKeyTaps, [Reference.JudgmentOutcomes and History.OutcomeRestart](../../tests/reference/README.md#judgment-and-gauge-comparison-69). Require FIFO parity under #94 | #69, #94, #70 |
| Ordinary LN versus CN, HCN and backspin | JudgeManager, BMSPlayerRule | Scoring.Ends, Scoring.HellChargeTicks and Reference.ChargeEndpoints | #67 |
| Mines, hidden sound and scroll changes | MineNoteModifier, KeySoundProcessor, LaneRenderer | [Event traces](../../tests/reference/README.md#mines-hidden-assignments-and-scroll) compare gauge, audio calls, modifiers and position | #68 |
| Standard updates disabled by modes 5–9, custom windows and effective CONSTANT/LEGACY. Separate assisted history | PatternModifier, BMSPlayer, MusicResult | Play.AssistedPlacement, History.GaugeAndAssistPartitions. Compare save eligibility after modifiers | #70 |
| Held 5 rerolls, 7 retains eligible seed at fade end. Failure START/SELECT quick retry bypasses Result | MusicResult, PlayerResource, BMSPlayer | Play.RetrySeeds, Stage.Retry, Stage.FailureRetryButtons, Stage.PreparationAndResultHolds | #40, #70 |
| 5 auto, 6 next replay, 7 replay on selection, score protection | MusicSelectKeyProperty, BMSPlayerMode, ReplayData, MusicResult | Autoplay and History tests. See [replay](replay.md) and Replay tests. Verify unchanged standard records and reproduced seed and inputs | #72, #73 |
| Restart, play, inspect previous best, retry and return | MusicSelector, BMSPlayer, MusicResult | History.Reopen and Stage.LocalPlayback cover parts. Repeat route with unmodified skins before sign-off | #40, #74 |

See [shared skin evaluation](skin-evaluation.md) for the updated runtime coverage, property inventory and boundary traces for #63.

## Seven-key placement and eligibility (#70)

Compare beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30 using self-authored seven-key fixtures and an offline Java oracle. Keep native playback independent. Compare each option 0–9 by source identity, sound and destination across seeds and branch choices including empty rows, dense chords, scratch and held lanes. Resolve branches independently, apply supported scroll, LEGACY and mine removal before placement. Preserve song times and route sounds by final lane. Check timing offset and unchanged modifiers.

Use maximum effective assist. Widened 400/400/100 and effective LEGACY give AssistEasy, light modifiers and options 5–9 give LightAssistEasy, failures stay Failed. Only level zero competes. Keep historical rows separate from new assisted previous and best records. Verify all-PG, failure and restart reads.

Exercise 5/7 through fade and START/SELECT failure paths with simulated input. Verify fresh launch, eligible seed reuse, assisted reroll, independent branch reload, draw sequence including equal results, and reset of audio and attempt state. Use isolated native tests, local read-only charts and skins, sanitizers and aggregate evidence.

### Detailed contract

For completed manual single-song plays only, pool new assisted attempts under assist-v2- plus gauge/shift, LN family, rank and total, independent of modifier combination or layout. Leave historical assist- pools readable in isolation, including old Max, without migration. Selection competitive bests use the latest standard group. Local result comparisons use the saved group. No changes to other modes or aborted plays.

Use level 2 for enabled widened preset (only custom choice), LEGACY with holds. Level 1 for CONSTANT with BPM/stop/scroll changes, mine removal with mines, guide with BPM variation, IDs 5–9 unconditionally. Other flags do not affect eligibility. Use chart-relative microseconds before lead-in. Preserve BGM and event times, apply display adjustment only for PG through Good within inclusive ±150 ms, signed nearest 30 ms steps. Route head, hidden and release by source sound at mapped lane including scratch. LEGACY removes releases.

Use Java Random nextInt with unsigned 32-bit placement seeds (negative sentinel excluded), ordered free lanes, occupied rows only, including empty lane draws after heads. Compare zero and high seeds. New placement draws use 24 bits like PatternModifier. Native session entropy remains independent of Java. At fade end held 5 wins over 7. START alone during failure acts like 5, SELECT alone like 7, both or neither continue to Result. Quick retry bypasses saving, Result saves once. Eligible 7/SELECT retain branch and placement as BMSPlayer restores replay.rand after reload. Otherwise draw placement then branch seed if branched, including coincident outcomes. Fresh launch draws both independently. Report mismatches by option and remaining differences.

## Lane speed and green number (#42)

Compare LaneRenderer.init, resetHispeed, changeHispeed and drawLane,
BMSPlayer.saveConfig and IntegerPropertyFactory at e58f5f88. Use the
header for Start and include it in Min and Max even with a change at zero.
Main counts taps, heads and explicit CN and HCN tails at their own BPM.
Ordinary LN tails and mines do not count. Resolve equal counts in the
order of the pinned Java 21 Double map buckets, including early splits and
the root-first iteration of crowded tree buckets. Fall back to the header if no note counts.

Panel 1 key 5 cycles Off, Start, Max, Main and Min. Panel 3 keys 4 and 6
edit the duration in milliseconds. Off uses saved hundredths. Fixed speed
is 240000 times the uncovered fraction divided by reference BPM and
configured duration. Disabled cover is zero. Apply the visibility limit below.
START and alternating keys subtract or add 0.25 in Off or a quarter of
entry speed in fixed modes. Ignore steps reaching zero or 20 and beyond.
Fixed steps are transient. Effective cover changes and SELECT duration edits reset
them using the chosen reference BPM. Both retries and a new chart start
from saved settings. Keep unlocked edits and configured duration.

Display speed truncated to hundredths. At each lane draw use the running
BPM and scroll at visual time, including events at equality. Divide 240000
times the uncovered fraction by BPM, speed and scroll, rounding to the
nearest millisecond. Nonpositive scroll yields zero. Expose this duration
and its truncated three-fifths green number on the following skin sample,
initially zero. STOP freezes distance. Sample hold endpoints and body
within half a design unit at each boundary and one millisecond either
side. Keep judgment and audio clocks independent.

### Seven-key cover and lift (#43)

Playback in F2 toggles SUDDEN+ and LIFT and shows stored thousandths
(0 through 1000). Preserve profile and replay formats and selection events
330 and 331. Raise the judgment line by enabled lift l, capped at 900.
Cover c hides thousandths of the remaining height from the top. Limit c
to floor(1000 × (900 − l) / (1000 − l)). Disabled values render as zero.
This intentionally reserves at least 10% of original lane height beyond
the upstream endpoint behavior. Preserve skin transparency and draw
order. Check line, taps, scratch and LN endpoints and body at 720p and
1440p. Skin numbers 14 and 314 show c and l, 316 shows floor(c ×
(1000 − l) / 1000). Green 313 uses integer three-fifths of the rounded
duration above. Lift alone never rescales speed. Effective cover changes
reset transient fixed steps and keep unlocked speed.

Follow ControlInputProcessor and JudgeManager at e58f5f88 for separate
adjustment and lane input. During manual loading and play, double START
on the same input route strictly within 500 ms toggles cover and consumes
the pair. Lane presses preserve the pair. SELECT, focus or device loss
and scene changes cancel it. With START alone held, a fresh scratch
press adds one thousandth (reverse subtracts). With only lift enabled,
invert direction and edit lift. Step from effective values and write
only on movement. With both disabled edit stored cover across its full
range and show it in 14 during adjustment. Axis ticks step once.
Repeat a single digital direction once per pump strictly over 50 ms
after its last step, by ten after strictly over 500 ms held. Stop on
release, overlap until both released, or pair cancellation. Preserve
captured edges for active judgment, never generate edges from repeats.

Both retries retain the view. Save manual changes at audio activation,
quick retry and results. Earlier exit discards unsaved changes. Keep the
initial replay view and exclude replay sessions from profile writes.
Autoplay and playback ignore adjustments.

The standard WMII_FHD play7ac layout does not display the white and
green pair. While holding START after a scratch adjustment or second
START press, show a native readout at (550, 120), 270 × 120 in 1920 ×
1080 top-left design units. Use effective white amounts or stored amounts
marked Off. Compute green immediately from current visual time, including
preload. Keep the skin sample order unchanged. Suppress the panel if
a relocated lane, gauge or BGA intersects it. Close on START release,
SELECT, focus or device loss and scene changes. START alone and a tap
released before the next frame leave no overlay.

### Independent timing controls (#44)

Use signed milliseconds from −500 to +500, zero by default. Input timing
is shared by keyboard and controller in a profile. Add it once to the
ordered song time of every edge including scratch, releases and loss of
focus. Positive judges later. A hit 30 ms FAST becomes exact at +30,
one 30 ms SLOW at −30. Keep scheduled minus judged time for FAST/SLOW
and the result histogram. Check both labels and the timing graph with
the installed WMII_FHD skin. Auto timing changes Display only.
Positive Display timing advances the lane clock, including scroll and
duration. Never shift the audio anchor, BGM, BGA clock or score with it.

Use signed microseconds internally. Preserve the 20 ms late-delivery
watermark W on the unadjusted clock. Clamp incoming time to at least
W + 1 before recording. Process deadlines through W plus Input, or
strictly before the corrected edge on input. Shift mine and hold checks
with the judge. Use the original event clock for keysound submission
and press animation. Convert judgment timestamps back for miss effects.
Keep observation-based animations on the scene clock. Finish on the
original clock with the existing five seconds of padding and flush the
judge through chart end. Failure still follows actual judgments.

Ignore input before the first audio anchor. A callback stall keeps the
last anchor until playback aborts, so releases still count. No added
preroll. The earliest reachable judgment is the first accepted capture
plus Input. At +500 ms with capture starting at zero, notes at 0 or
100 ms cannot be hit exactly. A note at 500 ms can.
Verify fixed traces for keys, scratch and holds at both limits and zero,
including late delivery, retry and replay. Compare isolated impulse
latency and BGM PCM independently of the configured offset.
