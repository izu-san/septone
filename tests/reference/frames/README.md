# Seven-key frame comparison (#82)

Use these tests before changing scene objects. Each observation pairs an RGB bitmap with a JSON array of visible skin destinations in emission order. Array indices give layers. The object key is its ID and one-based occurrence within that ID. A hidden object drops out. A duplicate disappearing can shift subsequent matches. Inspect both arrays when attributing a change. Boxes use bottom-left design units, cells use source pixels and -1 means the remaining full dimension. Values are emitted text or the reference property string when available. Digits can instead appear as cells. Native labels, lanes and graph primitives painted outside the skin list remain visible in the pixel comparison.

## Decision rule

Compare every pixel, including text and borders. Count a pixel once when any absolute RGB byte difference exceeds two. That allows one rounding step each for tint and compositing. Report every nonzero count in a 3 by 3 grid, indexed from the top left with integer cuts at thirds. No area budget. Allow half a design unit per box component for nearest-integer layout rounding. Compare cells, RGBA, values, presence and relative order exactly. A single mismatch fails equivalence. Missing inputs, omitted raster operations and unsupported callbacks block sign-off even if the compared subset agrees. Never mask a region or replace an expected frame to clear a failure. Retain both runs privately, explain any fixture or revision change, review it and track unresolved differences through #74.

## Reproduce

Use the [isolation rules](../../../AGENTS.md) for the entire process tree. From a clean Linux namespace use an empty environment, private network and IPC namespaces, private proc, tmp and minimal dev, no host runtime directory, display sockets, input nodes or session bus. Bind system libraries, tools, fonts, checkout, upstream classes and original skins read-only. Bind a fresh private output directory and the build tree writable. Verify mounts and socket isolation before launching. No window server is required. Use trusted local fixtures only.

Build with the linux preset and run `ctest --preset linux -R 'frames|Stage.Composition'` with Python 3.11+ and Pillow. CI uses only self-authored inputs and no JVM. The pulse fixture moves a red patch from 120 to 240 in ten milliseconds. The analytical oracle checks every pixel and layer at 9, 10, 11, 15, 19, 20 and 21 ms at 2560×1440. Independent mutations move the first key six units, hide the patch or delay it one millisecond. Each must change pixels and objects at 10 ms. Additional generated skins exercise the other three scenes and transitions at 2560×1440.

For original skins use the [pinned checkout and classes](../README.md), JDK 21 and Lua 5.4+. Set SKINS to the read-only parent of the two skin packs and OUT to an empty private directory outside Git. Run from the Septone root inside isolation.

```sh
set -eu
D=tests/reference/frames
mkdir "$OUT/classes"
export CLASSPATH="$OUT/classes:$CLASSES:$REF/lib/*"
javac -d "$OUT/classes" "$REF/src/bms/player/beatoraja/skin/SkinObject.java" "$D/Prepare.java"
python3 -B "$D/route.py" build/linux/frame_capture "$SKINS" "$OUT/native"
python3 -B "$D/reference.py" "$SKINS" "$OUT/native" "$OUT/reference"
python3 -B "$D/inventory.py" "$OUT/reference"
```

Use a fresh OUT for every run. Compare repeated native trees with `diff -qr`. Keep bitmaps, object files, diff JSON and logs local. Only aggregate counts are suitable for publication. The inventory checks completeness and reports differences. Its exit status indicates successful measurement, never parity.

## Frozen inputs and scope

[route.py](route.py) gives all inputs and integer scene milliseconds. Restart each group. Use the built-in preview list and a separate two-level folders.tsv fixture for timed open/back, empty history, first configuration items, zero custom offsets and first sorted matching PNG. Use the four entries in route.py unchanged. Freeze the two trees by hashing the sorted recursive file checksums locally. Pin the fontconfig matches and library versions before comparing across machines. The first run used Linux, SDL 3.4.22 software surfaces, Cairo 1.18.6, Lua 5.5.1, Pillow 13.0.0, Noto Sans CJK JP 131334 and Noto Sans 132055. Each target is rendered directly. At 1024×768 scale axes independently to expose 4:3 distortion. Windowed stage output remains 960×540.

Use the [eight taps](../README.md), seed 42, RANDOM, Normal, fixed duration 500, sudden cover 200 (300 during adjustment), no lift. The fail branch withholds all presses. Sample the actual Attempt trace and 500 graph bins. Decide and result feed held logical edges through Flow, including the 700 and 500 ms gates, graph change and exit commands. The last boundary observation can show the outgoing state after a transition command. Play timing is injected, including READY at 3501 and song start at 4702. Retry starts are isolated examples with seeds 42 and 43. These runs do not establish continuous session or reroll RNG equivalence.

The offline reference recompiles beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30 skin/SkinObject.java. [destinations.lua](destinations.lua) reuses Septone's restricted Lua environment and relaxed Decide reader, branching before destination filtering and layout. It supplies a subset of state, options and timers. [Prepare.java](Prepare.java) evaluates raw keys with upstream setDestination and prepare independently of native output. Pillow composites available image cells in declaration order. This measures destination behavior with a software reconstruction. It cannot establish full upstream player parity. It shares loader assumptions, uses initial sprite cells, approximates property values and omits specialized text, bars, blend and filter modes, rotation, shaders, dynamic graphs and gameplay rendering. Inspect unrasterized IDs in each report. Adjustment passes START and cover 300 to the state adapter. Its native labels and per-object offsets remain outside the reconstruction. Zero-area images are recorded separately as collapsed. The play script also attempted an unsupported clock callback. Full upstream framebuffer pairs and controller-driven object traces remain open in #82. For that check use the same inputs in an isolated upstream player, step its scene timer, record prepared objects in Skin.drawObject order and read the framebuffer before swap, flipping GL rows to top-left RGB. Compare those pairs separately under the same rules.

## Initial inventory

Septone base 3e417560e249130fcda74b6af909213c256b03c7 plus this harness. All 114 samples differed at each size. Percentages are differing pixels across all frames of a scene. Missing and extra count destination occurrences at 2560×1440, including naming and representation differences. These are triage counts, not independent defect counts.

| Scene and owner | Samples | 2560×1440 | 960×540 | 1024×768 | Missing / extra | Investigation |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Selection #84 | 43 | 49.25% | 54.65% | 53.76% | 1896 / 1553 | Song bars, panel widgets, values and scroll. Order differs in 10 frames |
| Decide #85 | 19 | 7.02% | 13.36% | 8.55% | 205 / 19 | Background alias, animated lettering and fade |
| Play #65 | 25 | 81.78% | 84.10% | 82.69% | 1949 / 200 | Lane primitives, HUD and READY |
| Result #65 | 27 | 90.36% | 91.04% | 90.77% | 2961 / 46 | Graphs, digits, native summary and retry overlay |

Track shared scaling, blending and sprite sampling with #83. See [region counts](regions.txt) for exact totals. Recheck every discrepancy with the full upstream renderer before #74.
