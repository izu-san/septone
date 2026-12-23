# M5 seven-key integration matrix

Compared Septone `18db01f81c4d2c2b73a3dff735efb12c884b8515` with
[beatoraja e58f5f8](https://github.com/exch-bms2/beatoraja/tree/e58f5f889784d3efd5891bb98b1e1615f5faed30)
on Linux x86-64. The reference JVM runs offline only. The native client
uses its own chart, input, audio and rendering paths. This report covers
single-song seven-key play for [#74](https://github.com/izu-san/septone/issues/74).

## Scene comparisons

Use the [frame procedure](../../tests/reference/frames/README.md) and
[exact clocks and actions](../../tests/reference/frames/route.py).
Fresh reference and native runs used the original installed Luxe_Flat
selection and Decide entries and WMII_FHD seven-key play and single-song
result entries. Use the eight-tap fixture, fixed layouts and seeds from
the route, then the five supplemental groups with tempo and hold variation,
table changes, panel switches, published art and seeded score history.
Times below are scene milliseconds. Inputs and timer changes are ordered
as in the route.

Compare 2560×1440 backbuffers before presentation. Count any pixel with
an absolute RGB channel delta above two. Allow half a 1920×1080 design
unit per box component. Require matching dispatch IDs, order, cells,
values and scene transitions. All 114 regular and 31 supplemental pairs
passed with zero counted pixels and zero object or transition differences.
No masks or area allowance. The native output also matched the earlier
paired native captures byte for byte.

| Scene | Outcomes | Related work |
| --- | --- | --- |
| Luxe_Flat selection | Pass, 43 regular and 31 additional. Initial row, previous/next and settling, enter/back through folders, each of panels 1–3 at 999–1302, return at 0/1, changed chart, stale row, rapid movement, held-button switches, signed offsets, arriving art and restored score | [Navigation](https://github.com/izu-san/septone/issues/64) and [selection](https://github.com/izu-san/septone/issues/84) |
| Luxe_Flat Decide | Pass, 19. Entry, 699–701 input gate, 2999–3001 timeout, skip and cancel at 700, fades and both incoming scenes through 1202 | [Decide](https://github.com/izu-san/septone/issues/85) |
| WMII_FHD play | Pass, 25. Load and adjustment around 3500, READY at 3501–4701, play at 4702–9702 including 5676–5678, failure and both reloads at 0/3500 | [Play objects](https://github.com/izu-san/septone/issues/65) |
| WMII_FHD result | Pass, 27. Failure, completion, bar/loop/gate around 100/300/500, graph change, exit through 2001 and both retries through 1502 | [Result objects](https://github.com/izu-san/septone/issues/65) |

## Runtime and rules

- [Comparison controls](https://github.com/izu-san/septone/issues/82) passed
  all 14 harness tests. Mutations detected a three-level RGB error, wrong
  or malformed box, wrong cell or value, reversed order and missing or extra
  occurrence. A two-level RGB change stayed within tolerance.
- [Evaluation](https://github.com/izu-san/septone/issues/63) and
  [shared rendering](https://github.com/izu-san/septone/issues/83) passed
  the five dedicated pixel and object probes with DejaVu Sans. The blend
  mode 3 diagnostic is expected on the synthetic tile.
- [Trace inventory](compatibility.md#seven-key-comparison-inventory)
  and [fixtures](../../tests/reference/README.md) cover #62 and #67–70.
  Reference and scoring tests passed for ordered BMS and bmson taps,
  LN, CN, HCN, backspin, mines, hidden audio, scroll changes, judgment
  boundaries, gauge recovery and scratch handoff. Seeded placement,
  assists, reuse and reroll passed. Autoplay (#72) and replay (#73)
  covered timing, eligibility, speed, storage, restart and compatibility.
- Controller routing (#40), nine-button panels, Decide cancellation,
  row restoration and relaunch passed with simulated input. The integrated
  build includes [gauge and layout](https://github.com/izu-san/septone/pull/100),
  [tempo and speed](https://github.com/izu-san/septone/pull/101),
  [cover and lift](https://github.com/izu-san/septone/pull/102) and
  [signed timing](https://github.com/izu-san/septone/pull/103).
  The six local reference tests and two real variable-tempo timing sweeps
  passed with the installed skins.
- Debug CTest passed 283 cases. All 13 local opt-ins passed separately.
  Targeted ASan with UBSan and separate TSan each passed 165 cases with
  nine local skips. Sanitizer results cover synthetic inputs.

## Real media and client runs

Use read-only assets and the local tests described in the reference guide.
Supply the chart digest for selection confirmation. LocalPlayback prepares
the whole song and advances a live attempt to results in 10 ms blocks.
It checks judgment count and samples the first cue of each populated track.
This measures mixing and sampled decoding separately from device delivery.

| Seven-key bmson files | Converted PCM per song (approximate) | Non-silent blocks per run | Outcome |
| ---: | ---: | ---: | --- |
| 5 | 217 MiB | 10,119 | Pass |
| 1 | 1,047 MiB | 14,207 | Pass |
| 5 | 1,601 MiB | 17,177–17,601 | Pass |
| 7 | 2,205 MiB | 12,232 | Pass |

All 18 files from four additional works passed LocalDecide and LocalPlayback
without audio warnings. The registered library contained no seven-key bmson.
Ten additional charts in other modes were outside this run. Thirteen of
the 18 failed the original aggregate limit. See the
[memory policy](../decisions/0002-bmson-memory.md). Five also had a
continuation exactly at decoded EOF. In the pinned ShortPCM.slice, the
remaining duration reaches zero and AbstractAudioDriver gets no sample.
The native mixer now preserves silent key positions and simultaneous layers.
The release sweep peaked at 2,500,860 KiB RSS with 166 major faults across
the child processes, including startup and file reads.

One real file each of BME, BMS and BML from the installed tables passed
with 11,773, 10,965 and 11,200 non-silent blocks. The source files had
two missing clips, two undefined references and 29 empty clips in total.
They exercised the [silent fallback](audio.md). Three nonempty JPEG cues
previously failed automatic format selection. The [still decoder](wmii.md#jpeg-cues-and-integrated-verification-74)
passed all three as artwork and BGA at the cue and five seconds later,
including replacement and a second pass. The synthetic long-metadata
regression covers numbered names and truncated input.

The separate [shared-layer pass](../../tests/reference/frames/README.md#isolating-shared-layers)
matched all 109 same-scene pairs (43, 17, 25 and 24 in scene order).
It sets aside five scene changes already checked in the full comparisons.
The probe at `380bf1481a77eeb421d7d250b96d2c43a7a5e7ee` restricts its
instrumentation to the draw loop so result hit testing remains intact.
The previous anchor matched both loops and stopped before capture.

### Full client

Separate cold launches used an isolated Xvfb display at 2560×1440 with
software rendering, simulated keys and a private PipeWire null sink.
One run used two real variable-tempo BMS songs. A second run used a
separate library with two 2,205 MiB bmson charts. Use F2 to set Input +30 ms
and Display −20 ms. Open the table, set Random and Hazard, confirm and
exercise adjustments. Let missed notes end play. Use the same-seed retry,
reroll, return to selection and change the offsets to −30 and +20 ms.
Play the second song, exit, restart and compare the saved profile.

Both routes passed. Each produced four records with three seeds. The first
two recorded placements matched, the third changed and the final selection
and settings survived restart. The BMS run also took a quick failure retry
before saving, as expected for that shortcut. Some short BMS failures had
no active samples before gauge stop. The large bmson runs delivered
non-silent blocks on every attempt. These are early-failure and retry
checks. The separate whole-song checks above ran to completion.
A four-tap bmson probe with exhausted continuations in the middle and at
the end produced four on-time judgments and only two audible attacks.

The large-song client peaked at 3,272,020 KiB RSS with up to 369,036 KiB
of process swap observed during concurrent tests. Repeating the route
alone yielded the same four records and three seeds, 3,276,128 KiB peak
RSS and no observed process swap (300 ms sampling). Neither run
establishes underrun-free operation under arbitrary memory pressure.

### Sound timing

[Scene sound](scene-sounds.md) checks passed. Stage.ReferenceCueBoundaries
used the Decide gate and cancellation, load at 3500, READY at 3501,
audio at 4702 and result fade with retry, reroll and leave. It checked
clear and fail branches. In an independent simulated client run, use
the eight-tap BMS with a trailing BGM note, a 48 kHz private sink and
distinct 250 ms tones in the system sound bank. Inspect 20 ms frequency
bins on the sink monitor. The observed order was selection, Decide,
cancel back to selection, Decide, then three READY / fail / close cycles
and selection again. READY started near 19.94, 36.56 and 53.92 seconds
of this recording. Fail gave way to close at 31.90, 49.26 and 66.66.
Both retries skipped Decide. Folder, scratch and panel cues were present.
These are observations from a live run with preparation delays. The
deterministic checks use scene clocks.

### Limits

Native settings and actionable errors remain client-owned. No remaining
skin-object substitute or unexplained difference was found on this route.
The full comparisons check observable results of the native implementation
on the specified fixtures, clocks and resolution. They do not establish
parity for arbitrary skins, unsampled frames or all media. Physical
controllers, speakers and acoustic latency were unverified. No physical
input devices or host display were accessible. Practice, course results
([#12](https://github.com/izu-san/septone/issues/12), M7) and personal
rivals (M8) are outside this matrix.
