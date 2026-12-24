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
Show outcome and final gap at Result and the last saved match on selection.
Compare final EX for win, loss or tie even on ordinary end failures.
A stopping failure, withdrawal or retry before completion is an early exit.
Record only started human matches. Keep immutable snapshots (including
generation parameters and actual EX) keyed by attempt ID in an additive
history table independent of regular records. Never count exits as extra
regular plays. Report save errors and make retries idempotent.

Test all comparisons, interrupted play, retries, excluded modes, DB errors,
legacy history and reload after changed settings/history. Check selection,
play graph and results with local assets on isolated displays.

### Precedence and recovery

- As for attempt_timing, explicitly allow transactional CREATE IF NOT EXISTS
  inside schema 1 without altering attempts. Result saves regular history first, then the match independently.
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
  with explicit refresh. Keep the play and result readouts. Use the skin controls on selection. Never set bot BP or lamp or submit to IR.
- Capture history, TSV order and settings once at startup/explicit refresh.
  Publish all resolved levels together after the scan. Never
  replace a resolved level on failure. Queue only failed match writes FIFO,
  draining before each new match write and stopping on transient errors. Test
  delayed level access and multiple locked retries followed by Result.
- Regular history retains #8 failure semantics and never waits for match
  retries. A failed match queue cannot reorder or prevent regular saves.
  Report an undrained queue until recovery. Crashes between commits can
  leave an unmatched regular score. Do not discard or overwrite conflicts.
- Copy history and close SQLite before scanning TSV peers. Resolve each
  distinct path once, omit unreadable, changed or unsupported peers. Keep
  matches unavailable until publication. Selection remains responsive.
  Count PG through Miss (including charge tails as judged), never Empty.
- Create or validate full schema 1 even for the first exit. No foreign key,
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
  resolved maximum. Only the rival entry starts a fixed match.
  Courses, autoplay and replay retain MAX. Assisted singles keep ordinary
  goals and fall back to MAX for a rival goal.
- In default_rivaldata the original click=2 image sends action 79 through
  preview.lua and Selection::click. Left steps back and right advances.
  Menu owns Off and the published slots in file order (one to three, default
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
