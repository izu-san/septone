# Seven-key framebuffer comparison (#82)

Compare **2560×1440 only**. The offline Java harness runs the pinned beatoraja MainController in a real LWJGL3 application. It reads the GL backbuffer after MainController.render and before swap. It checks both dimensions and the loaded skin path to catch fallback. Septone draws directly into an SDL software surface or an offscreen Cairo buffer of the same size. Windowed rendering is unchanged.

## Initial inventory

Reference revision `e58f5f889784d3efd5891bb98b1e1615f5faed30`. Septone base `3e417560e249130fcda74b6af909213c256b03c7` plus this harness. Two fresh reference runs matched byte for byte on all 114 RGBA frames, object lists and scene records. Native Debug and sanitizer captures matched each other. Between engines, 99 pairs differed in pixels and all 114 differed in metadata. The remaining 15 are end-of-fade samples within RGB tolerance. Five of these already show the next scene upstream while the native probe still draws the outgoing snapshot. Keep those samples and inspect the transition separately.

| Scene and owner | Samples | Differing pixels | Missing / extra occurrences | Investigation |
| --- | ---: | ---: | ---: | --- |
| Selection #84 | 43 | 69.13% | 1580 / 2680 | Background, bar titles, song details, scrolling and option panels |
| Decide #85 | 19 | 14.96% | 497 / 18 | Animated letters, lines, background alias and two transitions |
| Play #65 | 25 | 59.78% | 2495 / 200 | Lane art, READY, gauge, HUD and score graph |
| Result #65 | 27 | 60.99% | 3618 / 61 | Summary, digits, graphs, retry controls and three transitions |

Percentages include every pixel in every sample of a scene. [Regional counts](regions.txt) give totals by grid cell. Missing and extra count unmatched object occurrences, including differences in representation. They do not count distinct defects. Track common blending, sampling and scaling under #83. These differences block #74.

## Decision rule

Count a pixel once when any absolute RGB byte difference exceeds two. That allows one rounding step each for tint and compositing. Report every nonzero count in a 3 by 3 grid indexed from the top left with integer cuts at thirds. No area budget or masks. Allow half a design unit per box component for nearest-integer layout rounding. Compare cells, RGBA, values, presence and relative order exactly. A single mismatch fails equivalence. Keep unresolved failures. Never refresh expectations to pass a check.

[patch.py](patch.py) records destination IDs during JSON and Lua loading and draw dispatches in Skin.drawObject. Reference boxes use bottom-left viewport coordinates converted to 1920×1080 design units. Septone emits design units directly. Visible list indices give order. Key repeated IDs by occurrence, checking adjacent matches when duplicates disappear. Unnamed objects use their class. SkinImage and SkinNumber supply source cells in texture pixels, with four numbers per digit and -1 sizes for unspecified cells. SkinText and SkinNumber supply values. A dispatched object can still be clipped, transparent or empty. Neither list describes every internal primitive. Native text passes, generated labels, nested bars, graph primitives and shader effects require the full pixel comparison.

## Reproduce locally

Use [desktop isolation](../../../AGENTS.md) throughout, including builds and tests. The tested environment was Linux x86-64, JDK 21, OpenJFX 17.0.14, Xvfb, Mesa llvmpipe, SDL 3.4.22 software surfaces, Cairo 1.18.6, Lua 5.5.1 and Pillow 13.0.0. Freeze the two original packs and fonts by retaining recursive checksums privately. Use upstream's packaged fonts, skin fonts and the same system matches (Noto Sans CJK JP 131334 and Noto Sans 132055). Use only trusted local fixtures and a fresh private OUT directory outside the checkout. Keep original images, logs, traces and reports local.

Use an empty disposable WORK directory. Set REF to the upstream Git checkout, JDK to the JDK root and D to the absolute path of this directory. Export the pinned source. Populate WORK/deps with the Linux runtime classpath specified by the exported build.gradle.kts, including its selected local libraries, LuaJ, LWJGL3 and JavaCPP Linux natives, plus the Linux OpenJFX jars. Use the pinned parser jars. Exclude obsolete GDX jars from lib. The run used GDX 1.14.2, LWJGL 3.4.3, gdx-jnigen-loader 2.5.2, Commons IO 2.20.0, Codec 1.19.0 and Lang 3.18.0.

```sh
set -eu
umask 077
git -C "$REF" archive e58f5f889784d3efd5891bb98b1e1615f5faed30 | tar -x -C "$WORK"
# Stage the classpath described above before compiling.
(
    cd "$WORK"
    mkdir out
    touch run.json
    python3 -B "$D/patch.py"
    find src -name '*.java' >sources
    "$JDK/bin/javac" -encoding UTF-8 -cp 'deps/*' -d out "$D/Frames.java" @sources
)
```

Run from the Septone root. SKINS contains the two unmodified packs. XVFB names the server executable. [beatoraja.py](beatoraja.py) creates a separate bubblewrap environment for each group with private networking, IPC, tmp, proc and minimal dev. It checks isolation before launching Xvfb with TCP disabled. It binds the original packs read-only and redirects the selection skin's existing log file to disposable output. It requires a merged /usr layout with Mesa EGL and the log mount point present. Never fall back to a host display. Run the native commands in a similarly isolated environment with the build and OUT writable. No X server is needed for native capture.

```sh
python3 -B "$D/beatoraja.py" "$WORK" "$SKINS" "$JDK" "$XVFB" "$OUT/gl"
cmake --preset linux
cmake --build --preset linux
ctest --preset linux -R 'frames|Stage.Composition'
python3 -B "$D/route.py" build/linux/frame_capture "$SKINS" "$OUT/native"
python3 -B "$D/reference.py" "$OUT/gl" "$OUT/native" "$OUT/reference"
python3 -B "$D/inventory.py" "$OUT/reference"
```

Each name has a bitmap, object array, absolute difference bitmap and diff JSON. The inventory validates route completeness and reports differences. Successful measurement does not imply parity. For a second run use fresh output and compare the two sets of .rgba, .tsv and .scene files with cmp, and native directories with diff -qr. Review any changed fixture, dependency or revision before adopting its evidence.

## Inputs and limits

[route.py](route.py) defines the 18 independent groups and their scene milliseconds. Start each with empty history, first skin options and sorted wildcard choices. Use [eight taps](../README.md), a second title for scrolling, RANDOM seed 42, Normal, fixed duration 500, cover 200 (300 during adjustment), no lift. The simulated fail route presses only the first tap, because upstream skips results without a judgment. Final EX is 8 on clear and 2 on failure. No keysound is required. The offline search refresh and missing placeholder sound produce expected diagnostics.

[Frames.java](Frames.java) supplies logical inputs and steps the actual judge synchronously with the original press timestamps. Honor the 500 ms upstream lead-in on both sides. Play starts at 4702 ms. Result setup advances play in 50 ms steps after the first 10 ms. Retry uses 42 and reroll injects 43. Hold skip, cancel, exit and retry inputs through the final boundary in both clients. Each group starts with fresh input state. Native play uses snapshots and the Attempt trace. The transition command and next startup are independent samples. This checks screen output, excluding device polling, audio latency, RNG distribution and continuous end-to-end play. The test fixes the calendar to 2024-01-01 UTC plus scene time, derives uptime from the same clock and seeds LuaJ and gauge animation independently. This instrumentation operates only on the disposable upstream export. It leaves the renderer, scene drawing and original skins in place.

CI uses the self-authored pulse and generated scene fixtures, without Java or private assets. The analytical oracle checks a moving red rectangle at 9, 10, 11, 15, 19, 20 and 21 ms. Mutations shift its first key six units, hide the layer or delay it one millisecond. Each must change pixels and object metadata at 10 ms. The reader checks byte length, timestamp and geometry conversion. A synthetic two-row marker checks top-down row order after import. The upstream readback requests a vertical flip. For an end-to-end orientation check the importer requires more red clock pixels at the top of song-999 than in the mirrored bottom strip. A changed clock design requires reviewing this check. Validate the observed scene path and timer on every capture. Only the last sample with a matching transition command may report a new scene at zero.

## Shared rendering probe (#83)

Use the same disposable build, isolation and pinned upstream version described above. Run the reference command through the existing namespace launcher. Run prepare, native and compare inside the isolated native environment. Use paths visible in the corresponding namespace. PACK and both capture directories must be new. FONT refers to system DejaVu Sans Regular (2.37). The prepared pack contains a temporary copy of the font. Keep it private.

```sh
python3 -B "$D/shared.py" prepare "$PACK" "$FONT"
python3 -B "$D/shared.py" reference "$PACK" "$WORK" "$JDK" "$XVFB" "$OUT/shared-gl"
python3 -B "$D/shared.py" native "$PACK" build/linux/frame_capture "$OUT/shared-native"
python3 -B "$D/shared.py" compare "$OUT/shared-gl" "$OUT/shared-native"
```

The self-authored [definition](shared.luaskin) exercises the actual selection path, with no visible bar list and a generated 12×12 atlas. Keep the same eight-tap selection as the full route. Compare all RGB pixels and ordered object records at 0, 9, 10, 11 and 20 ms. The panel opens twice. Its rectangle must move at 10 ms, disappear at 11 and restart at 20. The unset digit callback must never emit. The bottom strip tests normal, additive, mode 3, multiply and inverse-destination blending. Mode 3 produced the same pixel as addition in this batch. The additional strip at y=690 in design coordinates tests transparent and half-alpha cells with modes 4 and 9 in both sampling modes. The final mode 3 tile follows a batch flush. To reproduce the warning documented in the [audit](../../../docs/specs/skin-evaluation.md), move that tile immediately before the modes 4 and 9 loop and regenerate both captures. The middle strips check filtered and nearest sampling, rotated clips, negative rotation and mirrored source orientation. The upper strip compares overflow, horizontal shrink and truncation. The red channel for a half-alpha 128 red tile over black is 65 at (700,750) after packed vertex alpha conversion. The Decide test uses the same value.

### Private evaluation trace

To reproduce the [inventory](../../../docs/specs/skin-evaluation.md#shared-rendering-audit-83), export the Septone revision into a disposable directory first. Use a fresh TRACE directory. The generator creates a new directory exclusively. In the disposable export only, substitute these instrumented Lua modules before configuring. No external script is loaded by the installed client. Run the builds and tests with the same desktop isolation. Mount the original skins, table snapshot and song tree read-only.

```sh
umask 077
python3 -B "$D/trace.py" "$TRACE/modules"
cp "$TRACE/modules"/*.lua src/preview/
cmake --preset linux
cmake --build --preset linux --target frame_capture selection_test
python3 -B "$D/route.py" build/linux/frame_capture "$SKINS" "$TRACE/native" 2>"$TRACE/route.log"
SDL_VIDEO_DRIVER=dummy SEPTONE_LUXE_FLAT="$SKINS/Luxe_Flat/music_select.luaskin" SEPTONE_SP_TABLES="$TABLES" build/linux/selection_test --gtest_filter='LocalSkin.*' 2>"$TRACE/options.log"
diff -qr "$OUT/native" "$TRACE/native"
```

Keep logs private. Tab-separated TRACE records start with entry and category. Group section, destination, field and callback records by entry before counting distinct definitions. The Decide reader records the whole JSON before background extraction. Lua records the configured pass. Sample records include initial evaluations and navigation. Within each sample inspect condition, op, timer, custom, write, api, call, event, click, imageset, digits, text, unresolved and emit records. A registered callback need not execute. A dispatched object need not cover any pixels. Compare the uninstrumented captures before accepting the trace.

### Selection dispatch and additional cases

Selection writes the ordinary primitive array to each `NAME.json` and the top-level destination sequence to `NAME.objects.json`. The latter includes transparent dispatches, the song-list object and the numeric input and source cells before individual digit draws. The native observer receives no reference data. The paired report uses the dispatch array for `diff` and retains the comparison against the ungrouped log in `primitives` for the separate layer audit. All scenes use the same unmasked pixel comparison.

Keep the 18 baseline groups. Run the following separately with fresh output directories and the same isolation as above.

```sh
python3 -B "$D/beatoraja.py" --supplemental "$WORK" "$SKINS" "$JDK" "$XVFB" "$OUT/extra-gl"
python3 -B "$D/route.py" --supplemental build/linux/frame_capture "$SKINS" "$OUT/extra-native"
python3 -B "$D/reference.py" --supplemental "$OUT/extra-gl" "$OUT/extra-native" "$OUT/extra-reference"
python3 -B "$D/inventory.py" --supplemental "$OUT/extra-reference"
```

The five independent groups use the same pack, clock and viewport. The first replaces the second synthetic song with [a hold and tempo fixture](variation.bms). The table group waits for each reference directory worker before sampling the completed index. The native snapshot contains one fresh song and one missing entry. The panel group switches held buttons and tests negative and positive offsets. The media group publishes a solid one-pixel stage file after the first sample and checks it on departure and return. The score group starts a fresh scene with one completed eight-note clear and a second unplayed song. Both harnesses supply the same player totals and record. These are controlled publications. Native tests separately exercise the asynchronous loader and history persistence. See [baseline counts](regions84.txt) and [additional counts](supplemental84.txt).

### Isolating shared layers

Keep the full comparison first. Use the same reference revision and the normal native and reference output directories above. Use a disposable copy of the patched WORK tree with its compiled classes and a fresh COPY directory. The following commands generate private masks and a second build. Keep both outside the checkout. Run builds and native programs in the isolated environment as above. Only the Java capture launcher needs access to the namespace tools.

```sh
python3 -B "$D/layers.py" audit "$OUT/native" "$OUT/reference"
python3 -B "$D/layers.py" masks "$OUT/native" "$OUT/reference" "$WORK"
python3 -B "$D/layers.py" instrument "$WORK" "$COPY"
"$JDK/bin/javac" -encoding UTF-8 -cp "$WORK/out:$WORK/deps/*" -d "$WORK/out" \
    "$COPY/tests/reference/frames/Frames.java" "$COPY/Skin.java"
python3 -B "$D/beatoraja.py" "$WORK" "$SKINS" "$JDK" "$XVFB" "$OUT/layer-gl"
(cd "$COPY" && cmake --preset linux && cmake --build --preset linux --target frame_capture)
python3 -B "$D/route.py" "$COPY/build/linux/frame_capture" "$SKINS" "$OUT/layer-native"
python3 -B "$D/layers.py" compare "$OUT/layer-native" "$OUT/layer-gl" "$WORK"
```

The filter uses trace IDs with image cells, text or digit arrays, including the black fill and explicit background and score aliases. It never reads pixel differences to choose layers. Java still prepares the scene. The disposable native build skips the hard-coded stage overlays after drawing skin objects. Five terminal scene changes have empty masks and are excluded from the pixel count. Check that the report covers 43 selection, 17 Decide, 25 play and 24 result pairs. Keep the ordinary comparison and its raw metadata unchanged. The [audit](../../../docs/specs/skin-evaluation.md#isolating-the-shared-draw-path) lists exclusions and scene owners.

## Decide composition (#85)

Use the original 19 Decide samples and unchanged reference setup above.
Decide now saves one record per dispatched destination, including transparent
sprites and complete digit cells. The native scene files also record the
drawn scene and elapsed microseconds. Input starts the fade after the current
draw. Timeout starts it before drawing. On the two terminal commands, capture
the incoming scene at zero. This supersedes the outgoing snapshot method for
Decide. The offline probe reconstructs the incoming scene and does not test
the window system. The simulated DecideReturnAndCarry test keeps the same
selection instance across cancellation, a row change and a second launch.

The comparison below uses the pinned revision above and the original eight
taps fixture. All scenes and clocks matched. Counts use the RGB rule above.

| State | Scene | Pixels over tolerance | Dispatch differences |
| --- | --- | ---: | --- |
| entry-0, input-699/700/701 | Decide | 0 | None |
| timeout-2999/3000/3001 | Decide | 0 | None |
| skip and cancel at 700/701/702/1200/1201 | Decide | 0 | None |
| skip-1202 | Play | 0 | None |
| cancel-1202 (direct entry) | Selection | 0 | None |

Use the full backbuffer without masks. The direct Decide fixture has no
prior selected song bar. On cancel it returns to the root with the chart
still in the player resource. On skip, compare the loading destinations
including transparent layers behind the black fade. The native lane
primitives do not count as additional skin destinations. The same run
matched all 43 selection pairs. No frame in the 114-pair suite increased
its pixel count over the main baseline at 70f1191. The 25 play and 27
result pairs still differ outside the two Decide handoffs. The startup
layers cover loading and READY only. Persistent play layers and the full
loaded-state option mapping remain in #65.

### Nearest sampling check

At b94e135 six pixels still exceeded tolerance at timeout-2999. To isolate
the sampler, use a disposable type 6 skin at 1920 by 1080 with a single
opaque 1920 by 1001 PNG encoding each column x as RGB (x % 256, x / 256
rounded down, 255). Use nearest sampling and a 2800 ms loop. Hold the
destination (-15, 23, 1920, 1001) through 600 ms and interpolate linearly
to (-175, -55, 2240, 1168) at 2800 ms. Read the pinned GL backbuffer at
2298 ms relative to timer 1. At screen x 790 the reference samples column
647 on rows 981 through 1012 from the top and 648 immediately outside.
The clipped quad's triangle gradients explain the change within one
column. Sprites.ClippedDiagonal checks the boundary with a one-row atlas.

### Continuous handoff check

Follow AGENTS.md. Inside a fresh isolated display and network namespace,
start Xvfb at 2560 by 1440 with TCP disabled, software rendering, an empty
profile and simulated input. Use a two-row table built from the taps
fixture with distinct titles and updated digests. Open the first song,
release confirmation before the gate, hold Escape across the gate and
check that the same row returns. Move down once and hold confirmation
through the gate on the second song. Also queue START immediately after
confirmation in the same input batch. Keep it down past the expected
READY threshold and check that audio does not start. Hold START through
loading, release both and exit with Escape. Sample the client window
throughout. Check the same mapped window ID, focus, dimensions, title
and visible content around the skin's intentional black fades. Repeat
with malformed Decide JSON in a disposable play root and check that
navigation still works after each failed launch. Sampling does not
measure display latency or prove delivery of every frame.

## Stage dispatch (#65)

For current captures use the ordered dispatch trace for play and result.
Internal lane descriptors, gauge segments and individual digit draws stay
out of the object list. The native probe now uses the incoming scene at
zero on result exit, retry and reroll, as it does for Decide. The transition
command comes from Flow. These offscreen samples recreate the incoming
stage and do not measure device teardown, preload delay or presentation.
The original inventory above describes the earlier outgoing snapshots.
