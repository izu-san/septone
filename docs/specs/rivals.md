# Local rival generation (#9)

Implement the [initial target algorithm](../client-design.md#initial-target-algorithm)
as a C++ service for [#10](https://github.com/izu-san/septone/issues/10).
Construct one immutable generation outside play from the regular history DB,
a priority-ordered list of table levels (each mapping SHA-256 to chart features),
a provisional percentage and named opponents with signed percentage point offsets.
Rebuild explicitly to refresh. Startup wiring, user settings UI, match selection,
pacing and outcomes belong to #10. Never write history.

Use descending insertion sequence. Read completed non-assist rows. Autoplay,
replays, withdrawals and courses never enter regular history. Exclude failed
unshifted Hard, ExHard and Hazard (the stopping gauges). Retain ordinary
end-of-song failures and loss annotations as in [history](history.md).
Each maximum is twice the sum of PG, Great, Good, Bad and Miss,
excluding Empty. Skip zero maxima. Propagate database and record errors.

Match the full history rules key for the chart. For other charts in the first
containing level use only the LN category (LN, CN, HCN or mixed), regardless
of gauge, rank or TOTAL. Represent each by its latest five eligible rates'
median. Exclude the target itself. Use midpoint medians for even counts.
For specialty weights use scratch heads and held heads divided separately
by total heads on the actual target and indexed peers, including unplayed
charts. Rescale each axis by the level minimum and maximum, including the
target. A constant or unavailable axis contributes zero. Count charge tails
only toward maximum EX. Reject invalid percentages and empty targets.

Verify temporary database reload, exclusions, independent bests, per-play
normalization, five-play and twenty-chart boundaries, sparse blending,
priority, out-of-table fallback, provisional labeling, frozen retries,
the three design examples, clamping and half-up rounding.

## Boundaries

- Use the assist key partition, independent of lamp. No holds means ordinary LN.
  Filter peers by eligibility and category, remove self, then take 20 distinct
  hashes by latest eligible sequence. Resolve local MD5 references using
  history identity before indexing. Omit unresolved rows and empty peers.
- Use the caller's resolved branch for each chart. A target is a value for
  that branch. Reuse it on retry. A branch change with a different maximum
  or features requires a new query against the same generation.
- Add base + scratch offset times scratch weight + LN offset times LN weight
  in points. Use finite offsets within ±100 and provisional rates in [0,100].
  Clamp, scale, and treat values within 1e-9 EX of a half as ties.
  Check reversed and intermediate weights and scores around 57.5.
- Read one snapshot. Construct before replacing a generation so errors leave
  existing targets available. On initial read failure the caller can continue
  play without rivals. A missing DB is empty.

## Single-song matches (#10)

Use the installed table order and local chart identities at startup. Cache
chart features for the generation. Rebuild on explicit selection refresh,
keeping the last good snapshot on failure. Offer opt-in opponents, editable
names, base, scratch and hold offsets and shared provisional percentage via
a dismissible editor with persistent settings. Show the selected comparison
and expose provisional status and the gap to the best in the editor.
Freeze the resolved chart, rules, generation inputs and selected target at
confirmation. Keep them across retries. Exclude courses, replay, autoplay
and assisted runs. No opponent preserves normal play.

Supply name, target, uniform pace (floor target EX scaled by judged scoring
units over maximum units), and signed player difference through skin fields.
Use the signed skin gap for completed outcomes at Result (#134). Show the
last saved match on selection.
Compare final EX for win, loss or tie even on ordinary end failures.
A stopping failure, withdrawal or retry before completion is an early exit.
Record only started human matches. Keep immutable snapshots (including
generation parameters and actual EX) keyed by attempt ID in an additive
history table independent of regular records. Never count exits as extra
regular plays. Report save errors and make retries idempotent.

Test all comparisons, interrupted play, retries, excluded modes, DB errors,
rejected schemas and reload after changed settings/history. Check selection,
play graph and results with local assets on isolated displays.

### Precedence and recovery

- Initialize matches and attempts in the same transaction. Result saves regular history first, then the match independently.
  A non-Result exit calls the same ID generator at settlement, writing only
  the match. Each attempt settles once. On failure show a warning on Result
  or selection. Retry pending writes on Result exit or next selection refresh
  request. Pending memory expires at application exit.
- Start at the Game audio clock start. Ignore loading cancellation and process
  failure. A normal leave, quit or quick retry before Result always means
  Early exit, including after the last judgment. At Result, judge.stopped
  always means Early exit (even on the last note), otherwise compare EX,
  including shifted survival and ordinary failure. Always use final target
  for the stored gap. Show latest insertion per chart regardless of rules.
- Use branch seed zero for matched selection and retain that branch through
  lane retries. Non-match branching is unchanged. Compare the best for the
  exact pending rules only. Use configured TSV order, first containing level,
  resolving local features in a background startup scan. Edits take effect only
  with explicit refresh. Keep play and Result readouts in the skin. Use the
  skin controls on selection. Never set bot BP or lamp or submit to IR.
- Capture history, TSV order and settings once at startup/explicit refresh.
  Publish all resolved levels together after the scan. Never
  replace a resolved level on failure. Queue only failed match writes FIFO,
  draining before each new match write and stopping on transient errors. Test
  delayed level access and multiple locked retries followed by Result.
- Regular history retains #8 failure semantics and never waits for match
  retries. A failed match queue cannot reorder or prevent regular saves.
  Report an undrained queue until recovery. Crashes between commits can
  leave an unmatched regular score. Do not discard or overwrite conflicts.
- Scan only matched `table:` paths in the [snapshot](chart-selection.md).
  Use chart identity for membership even when selected through a local folder.
  Pause before single or course launch without waiting for the admitted row
  to finish. Resume the same scan on return to selection, including failed
  launches. Keep the original history snapshot until explicit refresh.
  On shutdown wake and stop the worker before joining it.
- Copy history and close SQLite before scanning TSV peers. Resolve each
  distinct path once, omit unreadable, changed or unsupported peers. Keep
  matches unavailable until publication. Selection remains responsive.
  Count PG through Miss (including charge tails as judged), never Empty.
- Create or validate the full history schema even for the first exit. No foreign key,
  either record can stand alone. Never wait on locks. Log failures on quit.
  Quarantine conflicts with a persistent warning and continue valid writes.
- Switch immediately. Validate edits, keep defaults on malformed startup
  settings and retain active values on failed refresh. Label best as shared
  across branches. Test first exit, conflicts, lock and restart.

## Fixed selection (#133)

Reference beatoraja e58f5f8 under src/bms/player/beatoraja, PlayerConfig,
play/TargetProperty, skin/SkinProperty and skin/property/{EventFactory,
StringPropertyFactory,BooleanPropertyFactory}. The local catalog excludes IR.

- In Luxe_Flat default_optionpanel, option 21 and timer 21 reveal text 3
  and its neighbors at 300 ms. Texts 200–209 and 210–219 wrap at offsets
  −10 through −1 and +1 through +10. The layout uses nine on each side.
  In window.cpp route calibrated travel pulses and scratch presses through
  menu.hpp as signed 77 while holding START. Positive advances. Drop residual
  travel on panel changes. Preserve the choice on release and re-entry.
- Selection owns the pace, initially MAX. Cycle ranks A− through MAX
  (ceil maximum EX times 17 through 27 over 27), NEXT RANK and, when
  comparing, RIVAL followed by a space and the active name. This prefix
  activates the skin's rival tint. NEXT RANK takes the first higher threshold
  starting at 15/27, capped at MAX. Use pre-play competitive best or zero
  if unavailable. Keep the rank and best through retries and scale to the
  resolved maximum. Only the rival entry starts a match.
  Courses, autoplay and replay retain MAX. Assisted singles keep ordinary
  goals and fall back to MAX for a rival goal.
- In default_rivaldata the original click=2 image sends action 79 through
  preview.lua and Selection::click. Left steps back and right advances.
  Menu owns Off, Rotate and the published slots in file order (one to three, default
  three). Each slot can generate a provisional score. No selector before
  publication. Off removes the rival pace and resets it to MAX if active.
  Changing slots while targeting a rival changes that target immediately.
  Options 50/51 remain offline/online. Allow the selector image, hover and
  labels through the online gate locally. Text 1 and options 624/625
  reflect comparison independently of the pace.
- Clear old EX while reading. default_scoredata uses 271 on chart rows.
  Leave BAD/POOR 283/284 unset (−2147483648), keeping the gated gap hidden.
  Suppress the miss callback's zero substitute and omit lamp 371.
  Folders and excluded rows preserve the choice without a competitive EX.
  Confirm synchronously from the active generation even during lookup.
- No F6 or parallel target list. Only F7 opens the editor for the selected
  slot, then cycles fields. F8 edits. Escape or changing slots hides it.
  Drafts stay with their slots. The skin has no fields for these edits,
  provisional status, previous match, exact-rule gap or pending save recovery.
  F9 retries the immutable queue first, even Off. When clear and selected,
  save all drafts together and refresh. Keep edits during an outstanding scan.
  Off reloads history with the active slots without saving drafts. Preserve malformed settings
  until repaired externally. Show failed writes until recovery or exit.

## Match presentation (#134)

Ownership probe on e9960c8, Linux, isolated SDL dummy and software Stage sink.
Use LocalPlayback with a chart from the table, click 79, choose the rival
pace and confirm in Menu. Keep that Match in the snapshot. Sample play7ac
and single Result at 0, 150, 300, 900, 1450 and 2000 ms at 1280×720.
In selection.cpp the snapshot supplies name and target to preview.lua.
With 875 of 1751 judgments and zero EX, the trace and composite showed the following.

- WMII_FHD graph.lua reveals rival (text 1) from 850 ms, score-target
  (121) and graphvalue-targetdiff (153) from 1350 ms, gap opaque at
  1550 ms. Vertical graph-target and graph-target-final (114/115)
  grow from 1350 to 1850 ms. Target 2311, pace 1154, difference −1154.
- resultMain.lua fades targetName (1), target_exscore (151) and
  diff_target (153) from 100 to 300 ms. The gap was −2311.
  These automatic destinations need no action or modifier. The old Stage
  panels repeated fields even during fades and covered chart data.
- Use only the skin for completed matches. Positive, negative and zero
  final differences convey win, loss and tie regardless of clear lamp.
  Neither the gap nor the lamp distinguishes a stopped run from a completed
  failure. No destination reports local match writes. On single Result only,
  show Early exit for a stopped match and Unsaved matches for pending writes
  in compact noninteractive notices above the central artwork, clear of
  the side columns and save errors. Show immediately until dismissal. Keep
  session.cpp settlement, automatic retry on leaving Result and selection
  recovery via F9. Exits without Result use the existing selection report.
  No changes to skin assets, judgment, input or history.

Stage loads only the default play7ac and single Result layouts for matches.
Respect hidden graph settings. No fallback during animation. Compare
matched and MAX frames at 1280×720 and 2560×1440. Check the original
fields, graph heights and the old panel area through transitions.
The notice reports the queue as "Unsaved matches" on matched Result.
Matches::pending includes quarantined conflicts after synchronous submit.
Show both messages together when needed. Leaving Result dismisses the
notice and retries writes. Selection retains its warning for remaining
entries including conflicts, even when comparison is Off. F9 retries
transient failures. An unmatched run has no match notice.

At 2000 ms set play EX to pace ±1 and pace, then start fresh Results
at target ±1 and target with both Normal and Failed lamps. Visible digits
were −0001, +0000 and +0001 in both scenes. These simulated scores
test presentation independently of settlement. Names are restricted to
the editor's fixed list.

## RIVAL ROTATE (#118)

Supersede the old F6 proposal with #133's original action 79. Cycle Off,
each published slot, then Rotate in either direction. Show ROTATE as
the selected comparison (RIVAL ROTATE in the pace list). Keep F7/F8
for fixed slots and F9 for refresh. No added controls or overlays.
Use the #133 and #134 inventory, timing and dispatch above.
Preview the lowest target and best gap. Only confirming the rival pace
starts a match. Freeze every slot in the active generation at confirmation,
even if the preview was older. Keep fixed exclusions and ordinary
branching for an empty lineup. Sort stably by final EX, preserving file
order on ties. One entry behaves like a fixed match.

Publish the first entry before play on every attempt. After each judgment
skip targets strictly below cumulative player EX while another remains. Keep equality
and the last entry. Feed name, final target, uniform pace and signed
gap from one snapshot into the existing graph. Advance before settlement
even on exit, settle before resetting on retry. Save only the final active
opponent under existing rules, including for Result and last match.
Verify boundaries, jumps, retry and reload in deterministic tests and
check original selection, play and Result fields through transitions.

Rotate counts as comparing for 624/625. Selecting it closes the editor
and preserves drafts. F7 and F8 do nothing there. F9 saves all drafts
as for a selected slot. Slot count is fixed until restart. An empty
lineup uses MAX without a match, notice or write. Keep the selection on
return. Persist the entire active snapshot including generation parameters.
Use the existing last-match query and fixed-slot editor to inspect it.

In LocalPlayback with the original skins, click through to Rotate with
rival pace selected. Check the hidden panel at opening and the label
after 400 ms. In the #134 probe, change the snapshot from first to last
at 1450 or 2100 ms. Check text, scores, gap and graphs together at
1280×720 and 2560×1440. Check zero and one entry, equal targets,
multiple advances and a beaten final entry separately with simulated input.
