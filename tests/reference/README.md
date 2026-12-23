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
