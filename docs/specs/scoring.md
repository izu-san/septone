# Issue 6 deterministic scoring specification
Pin beatoraja 0.8.9 83574048ba489082eb46df7fe9806b464bf1f526, src/bms/player/beatoraja/play (JudgeProperty, JudgeAlgorithm, JudgeManager, GaugeProperty, GrooveGauge and BMSPlayer). Verify seven-key single-song Combo, standard rates, ordinary LN and one logical scratch. Build a native headless trace evaluator for #7. Chart metadata conversion, live integration, multiple scratch directions, CN/HCN, courses, assist options and persistence are separate work.

Accept chronological non-overlapping per-lane notes and ordered logical press/release edges in song microseconds, resolved rank percent (25..125), positive finite bounded TOTAL, selected gauge, auto-shift and bottom. Reject invalid ranges/order. Use input order within a timestamp then lane-order expiry, advancing through strict deadlines even in silence. Report note index, signed note minus edge time, judgments, combo, EX, all six gauge levels and active type, early stop and final lamp. Resolve shifts after each judgment (one reference player update per outcome). Fail immediately on zero with None. Continue keeps dead gauge, Survival switches to Normal, Best and Select-to-under choose highest qualified down to effective bottom. Require qualification before combo lamps.

Check both sides and equality at key and scratch windows, exclusive 500 ms scan, consumed and empty presses, Combo priority, held and released LN with worse endpoint, misses, TOTAL corrections, damage thresholds, zero latch, shifts, failure and clear via self-authored fixed traces. Compare against pinned Java windows and gauge calculations plus source walkthrough for manager and player decisions. Exercise real prepared charts read-only with explicit scoring parameters. No general compatibility claim.

### Boundary and trace contract
- Use 1..1,000,000 heads, lanes 0..7 (scratch 7), strictly separated within lane. Heads and optional later ends in [0, 10^12] us, edges in [-10^12, 10^12] us. Reject invalid enum values and nonalternating edges starting from up per physical direction (scratch +1 and -1 independently). Allow held keys at EOF. TOTAL in (0, 1000000]. Count each LN once.
- JudgeProperty lines 184-188, 230-275 use inclusive endpoints scaled by integer percent except fixed empty window. JudgeManager lines 386-405 exclude +500000 us even though the raw window includes it. Positive offset is early. Combo keeps the first pending head unless beyond late GOOD and a later one is within early GOOD. Empty POOR on consumed or too early targets damages gauges without consumption, EX or combo change. Ignore presses with no candidate. Expire at late BAD + 1 us (offset to deadline), after edges at that instant. LN scores once at release with worse grade and larger absolute offset (tail wins ties), early BAD uses tail offset per zero margin path. While held past tail score head at tail + 1 us.
- Use binary32 without contraction, double TOTAL as in GrooveGauge. Assist/Easy/Normal start 20, floor 2, borders 60/80/80. Hard/ExHard/Hazard start 100, zero permanent and unqualified. All cap at 100. Best scans through Hazard, Select through selection, both fall back to min(current,bottom). Use one player update per outcome as a deterministic sampling convention, including within chords. This does not predict frame-batched output. Failed on stop or unqualified (including dead Continue), otherwise full combo gives Max with only PG, Perfect with Great but no Good, FullCombo with Good. Otherwise use final gauge lamp (Assist maps to LightAssistEasy).
- Check Java decision excerpts with synthetic inputs in isolation where practical. No end-to-end JVM player claim. Real charts check invariants only.

Strict separation requires end < next head. An early release beyond BAD also scores BAD. Scale signed microseconds by rank then divide by 100 toward zero. Empty POOR permits Max and Perfect. Only active zero can stop play. In gauge order the non-combo lamps are LightAssistEasy, Easy, Normal, Hard, ExHard and FullCombo (Hazard dies on combo break).

### Reproducing the checks

Run the Linux presets and filter CTest with `-R Scoring`. For the reference use the pinned Java classes outside the checkout. Supply a model with 12 notes and TOTAL 240 to GrooveGauge with SEVENKEYS. Feed judgment indices 0,1,2,5,3,4,4,4,4,4,4,4,0 at rate 1. Compare all six single-song values after each update with GaugeReference. For Shift use two notes and TOTAL 240, MISS then PG, no assists, bottom Assist. Apply BMSPlayer lines 642–676 after each judgment, stopping on failure, and 869–888 at finish. Hazard yields Failed (stop), Failed (continue), Normal (survival), ExHard (best and under). Inspect JudgeManager lines 380–454 and 491–620 for candidate selection, release and expiry with the Windows, ComboAndEmpty and Ends inputs. Reference checks cover isolated calculations and branches. Native tests have no upstream runtime dependency.

### FIFO checkpoints (#94)

For seven-key play, the #69 pin e58f5f889784d3efd5891bb98b1e1615f5faed30
supersedes the original per-outcome shift and ordinary release conventions.
Keep all 52 reference checkpoints immutable. Require exact agreement.

- Close earlier timestamps before input. At one song microsecond process
  edges in arrival order, then visit lanes in ascending order. Within each
  lane settle pending BAD, due ordinary ends (pending or held), then misses.
  Live advance through T closes T inclusively after all its edges. Attempt
  flags late arrivals and scores at watermark + 1 us. Supply the effective
  timestamps to offline evaluation too. Offline
  evaluation drains all remaining deadlines. Preserve separate HCN crossings
  before judgment and live mine damage after judgment. Each tick shifts
  independently and a stop skips all subsequent phases.
- Apply combo, EX and all six levels after each judgment, preserving the
  zero latch. Shift or stop once after all judgments at this time. Each
  settled outcome carries its own levels and the post-shift active type.
  At failure only unresolved judgments (including pending ends due later)
  become MISS in history. The six-head Hazard chord saves two BAD, four
  MISS and BP 6.
- Ordinary LN releases use the worse grade. Compare head and tail offsets
  (note minus edge) by magnitude, preferring the tail on ties. Publish a
  nonpositive winner immediately with that offset. For a positive winner
  retain the grade and raw tail offset until checkpoint close for BAD or
  tail + 1 us otherwise. A press before settlement discards both and restores
  the original head. Only the attacking scratch direction can release.
  Release clears ownership and a new press during processing cannot acquire it.
- Combo replaces a pending head only strictly beyond late Good and with
  a later pending head inside inclusive early Good. Use the same effective
  windows as classification for both supported presets, including clamping
  widened PG and Great to the directional BAD limit.
