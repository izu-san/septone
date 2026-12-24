# Seven-key comparison traces

Use [beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30](https://github.com/exch-bms2/beatoraja/tree/e58f5f889784d3efd5891bb98b1e1615f5faed30). See the [coverage inventory](../../docs/specs/compatibility.md#seven-key-comparison-inventory) for owners and gaps. All charts and logical inputs here are self-authored. The sound name is a placeholder. No decoding of media is required.

Both files have one tap per lane at 120 BPM, without branches. Compare chart-relative song microseconds before any player lead-in. Use RANDOM 2, seed 42, no assists, Normal 2 without shift, standard windows at rank 125% (BMS 4, bmson 125) and TOTAL 104 (bmson 40% of 260). Each row of `presses.txt` gives a zero-based destination lane (scratch 7) and press time. No releases are needed because no lane repeats.

The offline probe uses lib/jbms-parser.jar ChartDecoder, then BMSPlayerRule.validate, LaneShuffleModifier, JudgeProperty.JudgeWindow, ScoreData and GrooveGauge. It pairs chronological heads with presses, checks the lane, counts consecutive combo judgments and samples after every press. This isolates the calculations from JudgeManager candidate search, expiry, frame batching, storage and the graphical player. Restrict this probe to ordered isolated taps within BAD. The header records rank percent, resolved TOTAL to one decimal and modifier assist flag (NONE or ASSIST). Rows use this column order.

```text
lane press_us note_minus_press_us grade combo cumulative_EX normal_gauge_hundredths
```

Grade 0–3 means PG, Great, Good, Bad. Round gauge to the nearest hundredth. Both encodings produced identical output in `expected.txt` and matched Septone on all eight rows, including the early PG boundary, one microsecond past late PG, a combo break and the wider scratch window. Final EX was 8 and gauge was 95.00. No claim about full player equivalence.

## Check and refresh

Linux CI runs `Reference.SevenKeyTaps` through GoogleTest discovery in stage_test. The native test feeds destination lanes through Attempt with a silent mixer anchored at zero. In an isolated build environment run the following commands.

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux -R Reference.SevenKeyTaps
```

As a negative control change only the last EX in expected.txt in a disposable checkout from 8 to 9. Rerun without rebuilding. Both comparisons failed on that row in the baseline check. Restore and rerun before committing.

For an offline refresh build the pinned upstream revision in a clean separate checkout following its build instructions (gradle classes with its required JavaFX-enabled JDK). Set REF to that checkout and CLASSES to its compiled main classes directory (Gradle build-gradle/classes/java/main). Use a JDK with support for those classes, e.g. 21 for a Java 17 build. From this directory in a headless isolated Linux environment run the following commands.

```sh
set -eu
out=$(mktemp -d)
export CLASSPATH="$out:$CLASSES:$REF/lib/jbms-parser.jar:$REF/lib/gdx.jar"
javac -d "$out" Trace.java
for chart in taps.bms taps.bmson; do
    java -Djava.awt.headless=true Trace "$chart" presses.txt > "$out/$chart.trace"
done
cmp "$out/taps.bms.trace" "$out/taps.bmson.trace"
diff -u expected.txt "$out/taps.bms.trace"
```

On a revision change, record the new full hash, review the upstream methods and inspect every changed row before replacing expected.txt. Keep separate outputs if the formats diverge and track the discrepancy with its owner. Update both probes together for changed inputs or options. Repeat the native and negative checks. Keep third-party Java, compiled classes and private material outside the build and repository.

## Skin object trace

At the same pinned revision, compile the self-authored SkinTrace.java against the upstream classes and lib/gdx.jar as above. Run `java -Djava.awt.headless=true SkinTrace` and compare stdout with skin.txt. SelectionTest.SkinTrace uses the same two-key destinations and compares all rows. Columns are loop, scene milliseconds, rounded x and alpha byte (or hidden). The one-shot case accelerates from 10 to 20 ms. The others move linearly from 0 to 10 ms. No chart, seed, input or device is involved. This compares SkinObject.prepare, excluding the upstream loader, GPU, frame scheduling and scene controllers.

Click rows follow the geometry samples. They contain the click type, button (0 left, 1 right), x, y and action argument. Test both axes independently in a 10 by 20 region at the origin. Zero denotes no dispatch. The native test observes the argument through a Lua callback.

See [paired scene frames](frames/README.md) for offscreen image and object comparisons, limitations and the initial difference inventory.

## Charge endpoints

[Charge specification](../../docs/specs/charge.md) and pinned revision above. The parser jar SHA-256 is 3aab146969095074114501dc84673a0b4920866471640f0a189771070cc6daa2. Use the same offline classpath plus the upstream runtime dependencies, Mockito Core 5.14.2, Byte Buddy and Byte Buddy Agent 1.15.4 and Objenesis 3.3. Run these commands in this directory with JDK 21.

```sh
javac -d "$out" ChargeTrace.java
for name in cn charge; do
  for ext in bms bmson; do
    java -Djava.awt.headless=true bms.player.beatoraja.play.ChargeTrace "$name.$ext" > "$out/$name.$ext.txt"
    diff -u "$name.txt" "$out/$name.$ext.txt"
  done
done
```

Identity placement, Normal, no shift. Both pairs have a key from 0.5 to 1.5 s, scratch from 2.5 to 3.5 s, then a tap at 4 s. Hit heads exactly. Each row gives key release and opposite scratch press in microseconds, then grade/combo/EX/BP/gauge hundredths per endpoint and tap. Release at 750001 breaks the hold. Press again at 1200002. Scratch reversal at 3800000 is after passive POOR expiry. The probe drives both scratch buttons on separate logical keys.

ChargeTrace uses the pinned JudgeManager, AbstractJudgeManager headless scoring path, parser, ScoreData and GrooveGauge. Mockito supplies the player environment, audio, timer and logical key state. Call advancePassing, processKeyEvent on edges and finishTime in FIFO checkpoint order. Advance by 10 ms at most, with a checkpoint one microsecond before each input. The broken HCN has one gain, two damage ticks and one recovery gain. At the scratch head the gauge reads 73.40. Sampling the old pressure on the input microsecond incorrectly produced 64.50. Reference.ChargeEndpoints matched all 36 schedules, including 180 grade and gauge observations. Native assertions check the final lamp using the BMSPlayer clear rules. The offline probe omits the graphical player, physical input, mixer and persistence. The C++ clock catches up on stalled frames. Strict layer validation and microsecond ordering are described in the specification.

Reference.ChargeSoundAndRetry checks synthetic layered PCM. With SEPTONE_PLAY_ROOT set to a local skin directory, Reference.LocalChargeFrames compares offscreen play pixels across encodings for active, broken and recovered states. The body slots follow LaneRenderer.drawLongNote and JsonPlaySkinObjectLoader, including the legacy HCN slot names. These are paired native frames, not a full cross-player pixel comparison.

## Mines, hidden assignments and scroll

Use the [event specification](../../docs/specs/events.md) and the pinned
e58f5f889784d3efd5891bb98b1e1615f5faed30 environment of ChargeTrace above.
Compile EventTrace.java alongside ChargeTrace.java. From this directory run

```sh
for ext in bms bmson; do
  java -Djava.awt.headless=true bms.player.beatoraja.play.EventTrace "events.$ext" > "$out/$ext"
  diff -u events.txt "$out/$ext"
done
```

Both self-authored encodings matched events.txt. The filenames are synthetic.
The Java probe uses the real JudgeManager and records AudioDriver calls
through Mockito. The C++ tests use simulated input and in-memory stereo clips.

| Scope | Observations on both encodings |
| --- | --- |
| #4 decoder | LaneEvents and EventSounds match the first two lines. At 1,000,000 us the mine has damage 10, the hidden sound is assigned, BPM becomes 240, STOP lasts 250,000 us and rate becomes 2. The tap remains at 1,750,000 us. |
| #26 gauge and sound | Pressing at 1,000,000 or holding from 800,000 gives 10 Normal and one mine cue. Untouched gives 20 and no mine cue. A hidden-only lane is silent at 100,000 and plays at 1,000,001. EventSounds also checks the exact assignment boundary and queue reset. |
| #42 modifiers and visuals | MineNoteModifier removes the mine. ScrollSpeedModifier restores 120 BPM, no STOP and rate 1. LaneRenderer uses the previous timeline's multiplier, giving 0.5 + 0.5 × 2 = 1.5 bars at the tap, or 0.875 with Constant. LaneEvents checks these distances. LocalMineFrames compares native WMII_FHD pixels across encodings with and without removal. |

This compares visual arithmetic and native frames, excluding upstream GPU
pixels and device output. The supported subset rejects conflicts, reverse
scroll and very large rates. JudgeManager
samples pressure in advancePassing before processing key judgments. Native
play commits ordered edges through the input watermark and applies damage
after simultaneous judgments. Clamping can therefore differ on ties.
EmptyKeyPrecedence uses head assignments. Upstream also inspects long-note
tail and processing state. TrailingMine checks native end and failure timing.

## Judgment and gauge comparison (#69)

Use only e58f5f889784d3efd5891bb98b1e1615f5faed30 here. The older
[scoring specification](../../docs/specs/scoring.md) describes the native
per-outcome sampling contract. This comparison also measures the differences
from upstream FIFO checkpoints. Use the ChargeTrace classpath above, with the
output directory first. From this directory in isolation run

```sh
javac -d "$out" ChargeTrace.java OutcomeTrace.java
java -Djava.awt.headless=true bms.player.beatoraja.play.OutcomeTrace > "$out/outcomes.txt"
diff -u outcomes.txt "$out/outcomes.txt"
```

Run the Linux presets from the repository root and filter CTest with
`-R 'Reference.JudgmentOutcomes|History.OutcomeRestart'`. No Java is used by
the client or CI. The self-authored inputs use identity placement and song
microseconds. Read outcomes.txt in three sections.

1. JudgeProperty.JudgeWindow gives signed late then early PG through BAD
   limits for keys, scratches and their ends at rank 100. Each side
   ends with the fixed empty limit (zero for ends). Rates are
   100/100/100 or 400/400/100. The probe verifies exact linear scaling for
   every integer rank 25 through 125 before emitting the compact table.
   The native evaluator checks equality and both adjacent microseconds
   for both head sides and early ordinary ends (14,544 cases). Another
   2,424 cases check the exclusive early scan and inclusive late empty
   limit on consumed heads at every rank with both presets.
   A held end settles at tail + 1 us before a late release. Outside BAD
   the native test also applies the fixed empty window and expiry rules.
2. Fifteen blocks start with resolved TOTAL and a grade string, 0–5
   in checkpoint count order below. Each outcome has a row of six
   binary32 bit patterns in gauge order followed by a dot. The next 30
   rows are selected gauge 0–5 then shift 0–4, each with six bottom columns
   0–5. Each token contains consecutive active gauge IDs, stop flag and
   ClearType ID separated by slashes. GrooveGauge receives a mocked model
   with 24 heads. BMSPlayer.updateGaugeAutoShift runs after every outcome.
   Use one key per second starting at 1 s. Play BAD, PG, Great, Good
   (200, 0, 40, 100 ms early), miss 16, then hit four PG. Repeat at TOTAL
   240 replacing the misses with PG. Five more runs at 240 cover Max,
   Perfect, FullCombo, a final BAD and two empty hits 400 ms early (before
   the first PG and after seven misses). Empty hits do not advance the
   head index. Read qualification and gauge clear type directly. The
   combo override follows source inspection of BMSPlayer for completed
   standard plays. All 2,700 runs agreed on gauge bits through stop, active choices, stop index
   and lamp. The bottom matrix exercises scoring directly. The live
   Attempt uses Assist as its bottom. UI coverage belongs to #41.
3. Each buttons.txt line starts a fresh run with preset (0 standard
   outcomes.bms, 1 widened widened.bms) and gauge (2 Normal, 5 Hazard),
   no shift. Each remaining triple gives time and two ordered signed
   one-based buttons. Negative releases, zero skips, 8 and 9 are scratch.
   Apply both states before JudgeManager.advancePassing, process the
   edges in order and call finishTime once, then check failure. The native
   path uses Attempt.button and tick with the 20 ms watermark allowance.
   Output gives time, cumulative PG/Great/Good/BAD/MISS/empty counts,
   combo, EX, active gauge hundredths and stop flag. This uses the same
   headless mocks as ChargeTrace. It excludes OS event delivery, physical
   calibration, #44 timing controls and the graphical player.

### FIFO checkpoint parity (#94)

All 52 live checkpoints must match the pinned rows. Compare the complete
live outcome prefix with offline evaluation at each checkpoint too.
This covers both lethal chord orders, delayed ordinary key and scratch
release credit, the same-time direction swap and both widened scratch
candidate boundaries. See the [checkpoint rules](../../docs/specs/scoring.md#fifo-checkpoints-94).

History.OutcomeRestart plays taps.bms at rank 125, TOTAL 104, ExHard,
Continue. The writer exits before another process reads the SQLite records.
It checks assisted and standard partitions, exact previous records,
counts, best EX and combo after a worse result. At 50 ms early, widening
changes eight Great to eight PG. BMSPlayer.java lines 216–223 and 980–1008
(source inspection) disable competitive updates for widening and award
AssistEasy on qualified runs, Failed otherwise. Standard qualified runs
use combo or gauge lamps. Septone now matches those lamps. The restart test checks two BAD and four MISS after the lethal Hazard chord and confirms that LEGACY and widened attempts on the same LN chart share the new assisted partition. Historical assisted records remain separate. The probe does not run upstream persistence or render a result screen.

## Placement and retry (#70)

Use the revision above, JDK 21 and the same compiled player classes and dependencies as OutcomeTrace. From this directory compile LayoutTrace.java into a temporary classes directory on that classpath and run `java -Djava.awt.headless=true LayoutTrace layout.bms`. Compare stdout with layout.txt. Repeat for the layout-stop and layout-tempo pairs. The columns are zero-based branch, unsigned seed, assist mask, option, effective level, destinations for WAV01 through WAV0A, hidden WAV0B, mine and LN end. A missing object gives -1. The native test reads the scheduled sounds by note index and applies the input mapping. No JVM runs in the client.

Reference.Layouts matched all 96 rows per option, IDs 0–9, including both arms of layout.bms, seeds 0, 42, 5489 and 4294967295, LEGACY and mine removal independently and together. The BGM-only row skips permutation. A 0.16 measure puts rows on the 40 ms threshold. Section.java creates timing rows then processes channels in declaration order. Truncating the third head row gives 119999 µs while playback rounds to 120000. Keep that distinction for placement. The second fixture adds STOPs on the mine, chord, redundant 120 BPM event, LN end and hidden rows. Each STOP delays subsequent rows only. The third fixture changes BPM from 120 to 240 at a 12-unit STOP. The resulting 62.5 ms delay distinguishes the new tempo from the old one. Using the old tempo for STOPs in a disposable native build produced 62 mismatched destinations. The trace checks logical sound routing, without waveform decoding.

Source checks at the same revision cover BMSPlayer modifier order, assist, failure and replay data, AbstractJudgeManager timing adjustment, MusicResult fade key order and PlayerResource reload. Eligible reuse restores replay.rand after reload. Play.RetrySeeds checks native draw order, Play.EffectiveAssist forces a coincident reroll and Stage tests exercise held buttons, offset rounding and fresh engine state. Native entropy and branch selection are independent of JVM entropy. Comparisons fix the branch decisions and lane seeds. Reference.RetryRoutes covers 320 simulated transitions through Flow, the session restart helper, placement and Attempt, without upstream window or device automation. The test constructs the two attempts and clips explicitly. The device teardown, live sample replacement and quick retry save bypass were checked by source inspection. Quick retry leaves the closing generation on Game, outside the Result save guard.

ScoreData.update in the reference allows clear-only promotion even with updateScore disabled. Septone deliberately keeps assisted lamps in local history alongside assisted scores. Selection shows the competitive group only, so a chart with only assisted clears has no competitive lamp. This prevents old assisted Max records from promoting a standard best.

## Seven-key speed (#42)

Use the [frame harness](frames/README.md) at the same pinned e58f5f88
with the first play group and Main fix. In the disposable test export
append these lines to taps.bms.

```text
#STOP01 96
#00009:0001
#00103:F0
```

Tick at 0, 3500, 3501, 4702, 5202, 6201–6203, 7201–7203 and
8201–8203 ms. Log getMainBPM, getHispeed and getCurrentDuration from
BMSPlayer.getLanerender after app.render. After logging at 6202 call
changeHispeed(true). After logging at 7202 call setDuration(500).
The 500 ms lead-in puts the first chart measure at 5202 ms.

| Through render (ms) | Main BPM | HS | Duration (ms) | Green |
| --- | ---: | ---: | ---: | ---: |
| 0–6202 | 240 | 1.60 | 1000 | 600 |
| 6203–7202 | 240 | 2.00 | 800 | 480 |
| 7203–8201 | 240 | 1.60 | 1000 | 600 |
| 8202–8203 | 240 | 1.60 | 500 | 300 |

Stage.LaneRendererTrace checks these samples from chart start. The
renderer's post-draw values become skin properties on the next draw.
Reference.LocalTempoFrames separately compares the center columns of
two WMII_FHD lanes at 1920×1080 with an equivalent constant-tempo
timeline and a deliberately displaced control. It covers a tap and a
hold spanning both the stop and tempo change. This is a native geometry
check. The original paired framebuffer route remains at 2560×1440.

For the tie case keep the header through WAV01 and replace the note rows
with `#00019:00010001`, `#00003:0000F000` and `#00103:F1F2F3F4F5F6F7`.
The reference returns Main 240 at entry. Both 120 and 240 have one tap.
The seven note-free changes cause an early bucket split on Java 21.

For the crowded tree case use header BPM 240 and define BPM01 through
BPM10 in half steps from 240.5 to 245. Use `#00019:0001`,
`#00108:01020304050607080910` and `#00119:01010101010101010101`.
LaneRenderer returns 240.5. MainTempoTreeGrowth separately inserts the
specified sequence into a Java 21 HashMap with Double keys and integer
counts and checks the first maximum at each recorded prefix.

### Signed timing (#44)

Use Replay.SignedTiming with the charge fixture above. Keep the same
anchor and shift the raw presses and releases by the negative of Input.
Require the four original perfect judgments and compare full traces
between current live input and legacy playback at each offset. Replay.TimingWatermark
covers one microsecond before, at and after the last accepted deadline.
Stage.TimingKeepsAudioClock puts the key impulse on the left at frame
48 and BGM on the right at frame 144 at 48 kHz. Sweep negative, zero and positive display offsets. Sample the installed lane separately with
Reference.LocalDisplayTiming, moving the tap by 100 ms each way.

For Stage.LocalTiming set SEPTONE_PLAY_ROOT to the installed skin root
and SEPTONE_TIMING_CHART to an original seven-key chart with an isolated
first tap after 100 ms and a rank where 40 ms is a Great. Run in desktop
isolation. Trigger the tap 40 ms early, on time and 40 ms late. Check each label. Check timing statistics and the result graph.

Measure output separately on an isolated PipeWire null sink. Use a
single stereo impulse without leading silence and no BGM on lane 7 at
500 ms, 120 BPM. Wrap Engine::mix in an audio::Output mixer and publish
the first nonzero frame's presentation time (block origin plus frame
index at 48 kHz) via an atomic. Send a simulated press when the anchored
song clock reaches 500 ms. Subtract the monotonic capture timestamp.
Check the sink monitor for the impulses. With five repetitions at each
of the former −30, 0 and +30 ms input settings and a requested 256-frame period, the local run
gave 6452–6458 µs over 15 presses. This is a callback presentation
estimate at that phase, not a physical or acoustic measurement.

## JPEG still fixture

`red.jpg` is a generated solid red image for Stage.JpegMetadata. Recreate
it with FFmpeg in isolation. The test adds APP1 segments in memory.

```sh
ffmpeg -f lavfi -i color=c=red:s=32x32 -frames:v 1 -c:v mjpeg -f image2pipe - > red.jpg
```
