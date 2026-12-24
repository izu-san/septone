# Design proposal for a personal BMS client

2026-12-21 | Target environment: the local CachyOS system. This document describes the intended client. See the [specifications](specs/README.md) for individual features.

## The play loop

Open a difficulty table and choose the next song based on the previous result. Pick a lane layout and gauge, then play with BGA. From the results screen, request a retry, reroll the layout or return to the same position in the table. Grade courses use the same selection, gameplay, and recording systems.

## Feature inventory

**Confirmed play conditions** — Seven keys plus scratch on the 1P side only. Judgments, gauges, and LN handling follow upstream beatoraja. Double play, other key counts, switching to LR2-style or DX rules, and migration of old databases are out of scope.

The [roadmap](../README.md#development-roadmap) sets the implementation order. Match beatoraja for local seven-key play first. Complete [grade courses](specs/course-entry.md) before introducing personal bot rivals. Follow the [daily play sequence](../README.md#daily-play-sequence) through M9 before final hardware qualification. Rival fields below describe the later M8 extension.

| Feature | Initial capabilities | Lower priority |
|---|---|---|
| Difficulty tables | Browse by table and level, show clear lamps, personal bests, mark missing charts, restore position | Automatic downloads, recommendations |
| Randomization | Preserve upstream seven-key layouts, focusing on normal, MIRROR and RANDOM. At result fade completion, key 7 keeps the placement seed when score updates are enabled. Key 5 requests a new seed. Assisted plays with score updates disabled draw a new seed on either key | New layout modes |
| Gauges | Preserve upstream types and auto-shift. Record selection, changes, mid-song failure and actual clear type | Additional gauge systems unlikely to see use |
| Judgments | Regular keys, scratch, LN, FAST/SLOW, adjustable display timing with unshifted live input | Simultaneous scoring under multiple rulesets |
| BGA | Synchronized video and still images, layers, miss effects, visibility toggle | Video output for streaming |
| Grade courses | Courses from tables, song order, restrictions, gauge carryover, per-song results and overall pass/fail | Course editor, online grade certification |
| Score history | Personal bests, previous result and history per song | Universal conversion tools for other clients |
| Personal bot rivals | Multiple opponents that adapt to recent results, each with configurable strength and specialties. Choose a fixed opponent or rotate through frozen targets during play | Public rankings and external servers |

**Shared requirements** — Use original beatoraja skins unchanged. These features also require song registration, input mapping, keysounds and BGM, speed and lane adjustments, song selection, results and settings screens, and persistent storage.

**Deferred for now** — IR, Discord, stream requests, replay video export, shops, text-to-speech, multiple users and other operating systems. Features omitted here may still be useful later. Preserve upstream behavior when a skin references an unset value.

## Lessons from existing clients

- LR2 lets players select songs, change options and retry without switching away from their controller or keyboard.
- Draw on beatoraja's per-screen skins, difficulty tables, courses, keysounds, BGA and integration of song selection with scores.
- LR2oraja illustrates how combining different judgment windows and gauges changes the meaning of a record. Compare personal records using the effective play conditions.
- Follow beatoraja and the active skin for scene timing and retry behavior. Protect original files during database recovery.
- Follow BMZ in keeping distinct records separate and reporting the number of charts that failed registration.

See the [client comparison](bms-client-comparison.md) for supporting evidence.

## Implementation foundation

Build a new native Linux client in C++23. Use upstream beatoraja as the reference for skins and gameplay. The runtime must work without a JVM, Java launcher or existing client installation. See the [native architecture](native-architecture.md) for the rationale and validation scope.

### Screens and data flow

1. **Song selection** — Match table entries to local charts by hash. Share records across tables for the same chart and restore the cursor by table, level and chart. Keep the last valid table available if a refresh fails.
2. **Confirmation** — Choose play options in selection. Let Decide advance on the skin timer. Track the chart branch and placement seed separately. Follow the reference when reloading branches and deciding whether a retry can reuse a placement.
3. **Gameplay** — Convert input timestamps to song time on the audio clock. Judge notes and trigger sounds independently of rendering. Keep table updates, history aggregation and rival generation outside gameplay. Report BGA loading errors and omit only the visuals. Warn about missing required keysounds before play.
4. **Results** — Update personal bests and the corresponding table row only after a successful save. Reset held inputs, gauge, audio and video time on retry. Carry only course-defined state between songs. Quitting early or retrying an individual song cannot award a course pass.
5. **Skins** — Convert JSON and Lua into shared rendering data and reproduce upstream properties and events. Read originals without modifying them and store settings and caches separately. Expose saved results through the reference skin properties. Skin authors should need no custom changes.

## Judgment and record keeping

Use the revision pinned in [#62](https://github.com/izu-san/septone/issues/62) for comparisons. Record the reference revision with each trace and recheck older fixtures before relying on them. Inspect the implementation to understand how chart RANK, extended judgments, TOTAL and LN definitions interact with client settings. Check empty hits, presses and releases, scratches, note selection order and gauge corrections. Use identical input sequences in tests to pin down judgments and gauge progression. Published timing windows alone are insufficient. Preserve upstream categories when the handling of undefined LN types changes. Course gauge and layout constraints take precedence. If any song uses an unsupported key count, explain why the course cannot start. Skipping that song must never yield a pass.

Store attempts in SQLite and derive previous and best records from completed attempts with the same chart hash and effective conditions. Save each match result in the same transaction as its attempt. Keep the rebuildable chart index separate. See [score history](specs/history.md).

- **Song selection** — Display highest EX score, lowest BP and best clear lamp separately. Distinguish unplayed charts from zero scores.
- **Results** — Show the current result, pre-play best and previous result. Add the gap to the bot in M8. Never combine a highest EX and lowest BP from different days into a fictional play.
- **History** — Track timestamp, chart ID, effective rank and TOTAL, LN category, layout and seed, gauge, clear type, EX, BP, judgment counts, completion status, opponent and target. Store courses separately with song order, restrictions and grade version. Exclude bot scores from player statistics.
- **Protection** — Reuse the attempt ID on save retries to avoid double counting. Report save failures and preserve the database.

## Personal bot rivals (M8)

**Design goal** — Offer an opponent just above the player's recent skill level alongside multiple opponents with individually configurable strengths and weaknesses. Generate all rivals locally. The numbers and update schedule below are provisional.

### Match flow

1. Set each bot's name, base strength, strengths and weaknesses. All bots share one estimate of player skill. Switch opponents during selection to find close matches or songs where the player trails.
2. Refresh the baseline at startup using history through the previous session. Targets stay stable across repeated retries and immediately after wins. Allow manual refresh only during song selection.
3. For fixed matches, freeze the opponent at confirmation along with the target EX and generation parameters. Display the target pace on the skin's target graph during play. Start with a uniform pace and never fabricate keystrokes or clear lamps. Compare EX scores on completion and distinguish ties from early exits.
4. Show the original opponent and score gap when revisiting results. Never recalculate past outcomes using current skill or bot settings.

### Initial target algorithm

Use completed, score-eligible regular plays with the same LN category. Exclude autoplay, mid-song failures, individual songs within courses and assisted plays. Divide each play’s EX by its own maximum possible EX. For same-level estimates across charts, include different ranks and TOTAL values. For example, 800/1000 and 1600/2000 both contribute 80%. This estimate does not affect personal best comparisons.

- Take the median EX rate of the last five eligible plays on this chart with matching effective conditions. With sparse history, blend it toward the median of representative values for the 20 most recent distinct charts at the same level in the same table. Give each chart one vote to limit the influence of repeated retries.
- Let n be the number of available plays on this chart, capped at five. When both estimates exist, give the chart estimate weight n/5. Use the sole available estimate otherwise. For charts in multiple tables, choose the reference table by configured priority so the selection path cannot change the opponent.
- With no data on day one, allow a provisional baseline EX rate and label the result “Provisional target”. Use chart-specific history even for songs outside all tables.
- Add bot strength and chart-specific adjustments to the baseline EX rate, clamp to 0–100%, multiply by the maximum score and round to the nearest integer, with halves rounded up. Express offsets in percentage points. Start with scratch and LN ratios, scoring their relative prevalence within the level from 0 to 1. Apply zero adjustment on any axis with insufficient comparison data. Add more complex chart analysis as needed.

Example with a maximum score of 2,000, an estimated EX rate of 80%, scratch prevalence of 1 and LN prevalence of 0.

| Bot | Base offset | Scratch adjustment | LN adjustment | Target EX |
|---|---:|---:|---:|---:|
| Slightly ahead | +1 | 0 | 0 | 1,620 |
| Scratch specialist | +1 | +3 | −2 | 1,680 |
| LN specialist | +1 | −2 | +3 | 1,580 |

A bot tracks recent skill and may fall below the personal best. Beating a bot and setting a personal best are independent achievements.

**Proposed skin integration** — Share match data across selection, gameplay and results. Supply upstream-compatible rival names, scores and differences to skins. Keep the selected rival and in-game target consistent. Follow the [skin ownership procedure](development/skin-ownership.md) before proposing an overlay. Limit it to information the skin cannot convey. Leave clear lamps and BP unset for rivals without actual records and never submit bot results to IR.

**Rival rotation** — In [#118](https://github.com/izu-san/septone/issues/118), freeze the candidate list at confirmation. Start at the lowest final EX on each attempt and advance only when the player exceeds the current target. Stop at the highest target and record the final opponent.

## Milestone acceptance criteria

| Milestone | Work | Verification |
|---|---|---|
| 1 | Launch on Linux and select songs with an original skin | Select a chart from a table using a temporary development skin such as Luxe_Flat without writing to the original |
| 2 | Play a single 1P seven-key song with BGA | Save results with upstream judgments and gauges, access history after restart and choose between same-layout retry and reroll |
| 3 | Configure settings and IIDX controllers | Validate settings, save atomically and restore bindings after restart. Keep a single settings format during development. Verify controller-only play and retry. |
| 4 | Apply chart rules and practice options | Verify chart conditions, gauges, speed, lane adjustments and display timing across retries and restarts |
| 5 | Verify seven-key compatibility | Check skins, charts, judgments, placement, autoplay and replay against the reference in [#74](https://github.com/izu-san/septone/issues/74). The dedicated Practice mode is out of scope. |
| 6 | Verify sustained play with ordinary songs and retries | Measure latency and stability during sustained play and verify saved options and scores after restart |
| 7 | Verify grade courses and record consistency | Handle passes, mid-song failures, quits, missing songs and unsupported key counts correctly. Exclude course data from single-song estimates |
| 8 | Register multiple bots and connect selection to results | Play with empty history, keep targets stable on retry and preserve past outcomes when skill updates at next launch |
| 9 | Configure daily play and optional local OBS overlays | Restore the display and library, change skins, find and preview songs, verify radar and BPM warnings, then check live play and history in OBS browser sources on loopback. |

Track remaining work and verification in the [project milestones](https://github.com/izu-san/septone/milestones).
