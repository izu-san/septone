# X11 memory after play (#107)

2026-12-23, base `f93eb15ca808ca9971751c4d51b09aeca95a26a4`.
See the [ten-return baseline](../19/README.md#repeated-samples-per-return).
This opt-in experiment changes only a disposable client.

See also the [follow-up heap profiles](heap.md) for allocation sites and Lua collection controls.

## Protocol

Use [#19's environment, assets and isolation](../19/README.md#reproduction)
with a 900 s timeout per process tree. Follow [desktop protection](../../../AGENTS.md)
before launch. Check the private network namespace against the host, empty
display and runtime locations and absence of input and GPU nodes before
starting Xvfb. Use a fresh virtual display, session bus, null sink, player
data and one-row table per process, with fixed selection and effect banks.
Use the same A (23671-byte BME, software) and B (68880-byte BMS, OpenGL)
configurations. Their differences include the chart, renderer and play time.
Compare within a configuration.

From a disposable checkout of the base with `experiment` pointing here,
apply this instrumentation alone, without the #19 patch.

```sh
git apply --unidiff-zero "$experiment/client.patch"
cp "$experiment/sample.hpp" src/
```

Use #19's build flags with `-fsanitize=leak` by default. For AS16 and AS1
use `-fsanitize=address,undefined` and
`ASAN_OPTIONS=detect_leaks=1:quarantine_size_mb=16` or replace 16 with 1.
Leave LSAN_OPTIONS unset. Run the #19 client command only inside isolation.
Use COUNT=32 unless specified. Set MODE as follows.

- `m` starts play, fails on first miss with Hazard and returns via Result.
  Run twice in separate processes for each of A and B. Repeat B once per
  ASan setting and once in a separate LSan build inserting
  `if (!samples) __sanitizer_purge_allocator();` immediately before
  `sample("select", cycles);` (B purge). This includes block zero.
- `n` (B reload) opens and reads the chart, silences audio and takes the
  normal selection music, record reset, resume and refresh path, skipping
  only the call to play. It omits score changes and time in play too.
- `r` runs 32 attempts in one session (B, twice). At each eligible Result
  the probe pauses the session loop for seven 100 ms waits and reads,
  then sends retry or final return using the pre-wait event time.
  Compare Results only. Prepared song data can remain live.
- `s` leaves the highlighted selection running. Use COUNT=230 for A,
  180 for B, 190 for the B AS16 repeat and 100 for B's retry and reload comparisons.
  The sampler takes seven readings per block including block zero, at
  least 500 ms apart. For returns and reloads the wait restarts after
  successful selection refresh. All client runs also request allocator
  release once after the last selection reading, before synthetic quit.

For the stage control use the [#19 control](../19/README.md#controls)
with X11 and OpenGL, standalone LSan and compiler option
`-include "$experiment/sample.hpp"`. Replace the block from
`long pages, rss;` through the statm print ending in `rss * 4);` with
`sample("batch", i);`. Compare `sdl` with `canvas` (three joined Canvas
lifetimes per batch after batch zero). This isolates minimal stage
construction and presentation, excluding skin and gameplay work.

The original series omitted the `if (name == "Swap:")` block in
[sample.hpp](sample.hpp). After observing large RSS losses, repeat
B twice (B3 and B4), AS16 and AS1 once each and the B and AS16 idle
controls with that block enabled. Check one SWAP line per MEM reading.
This adds the kernel Swap counter in KiB from the same rollup.

For the final comparisons keep Swap enabled. Repeat two A returns
(A3 and A4), two B retry sessions (3 and 4), and B purge. Include
fresh idle runs at COUNT=222 for A, 105 for B retries and 190 for AS1.

## Analysis

Keep logs private. Each MEM line gives screen, index, SDL milliseconds,
RSS, anonymous, file and shared-memory PSS, live allocation and sanitizer
heap size in KiB. Use smaps_rollup for RSS too, replacing #19's statm
estimate. Heap size is an allocator counter, not resident bytes.
Take component-wise medians of each group of seven, one reading per
batch for controls. For each idle comparison subtract the first median
timestamp in each series and pick the nearest idle block at each target
time. Fit ordinary least squares against ordinal index in each window.
Use returns or reloads 1–16 and 17–32 (exclude pre-play block zero),
Results 1–16 and 17–32, batches 1–50 and 51–100. Use identical indices
for matched idle. Slopes are descriptive, with no independence assumption
for successive samples. Processes overlapped. File PSS can move when
other processes share or release pages.

## Results

Each slope cell gives **RSS / anonymous PSS / file PSS / live heap /
allocator heap size** in KiB per step. Seconds span the first and last
median. RSS levels show the first two and last medians in KiB. Release
is the last single selection RSS minus the immediate post-purge RSS,
even for retries (after leaving Result). Idle rows use subsets of longer
runs, so omit release.

Swap shows the first and last median in each window in KiB. A dash
means unrecorded. Early paging can mask growth even in the repeats.
Treat large losses in uninstrumented runs as inconclusive, including
A1, A2, B1, B2, AS16, AS1, retry 1 and the falling idle comparisons.

| Process | Swap | s | Early | Late | RSS levels | Release |
| --- | --- | ---: | --- | --- | --- | ---: |
| A3 | 0 / 0 / 0 / 0 | 778 | +312.6 / +312.6 / +122.7 / +4.3 / +68.5 | +34.0 / +34.8 / +702.2 / -40.7 / +0.0 | 522688 / 535908 / 542400 | 4448 |
| Idle for A3 | 0 / 0 / 0 / 0 | 777 | +0.0 / +0.0 / +119.8 / -23.1 / +0.0 | -3.0 / +0.0 / +689.8 / -18.4 / +0.0 | 522496 / 522248 / 522216 | – |
| A4 | 0 / 0 / 0 / 0 | 778 | +306.3 / +306.3 / +151.7 / +52.0 / +79.8 | +35.5 / +36.2 / +700.5 / +20.8 / +0.0 | 520240 / 533508 / 540032 | 6884 |
| B retry 3 | 0 / 0 / 0 / 0 | 361 | +32.7 / +32.7 / -27.0 / -6.1 / +5.6 | +14.9 / +14.9 / -2.1 / -2.2 / +0.0 | 1194412 / 1194776 / 1195372 | 3284 |
| Idle for B retry 3 | 0 / 0 / 0 / 0 | 359 | -11.6 / -11.6 / -213.9 / +68.7 / +0.0 | +0.1 / +0.1 / -2.5 / +37.8 / +0.0 | 484788 / 484228 / 484248 | – |
| B retry 4 | 0 / 0 / 0 / 0 | 361 | +31.9 / +31.9 / -27.5 / +7.8 / +5.6 | +15.0 / +15.0 / -2.1 / +10.8 / +0.0 | 1196336 / 1196704 / 1197280 | 3172 |
| B purge repeat | 0 / 0 / 0 / 0 | 617 | +380.9 / +380.9 / -2.7 / -0.2 / +135.5 | +51.0 / +51.3 / +526.6 / +40.3 / +0.0 | 482848 / 504528 / 512168 | 1536 |
| B3 | 0 / 1988 / 1988 / 1988 | 632 | +385.2 / +385.3 / +204.9 / -66.8 / +173.6 | +36.6 / +36.6 / +341.9 / +14.3 / +0.0 | 486196 / 508176 / 516272 | 3348 |
| Idle for B3 | 0 / 2044 / 2044 / 2044 | 634 | -2.1 / +0.5 / +150.8 / +17.6 / +0.0 | +0.0 / +0.0 / +401.1 / -26.1 / +0.0 | 486736 / 486248 / 486208 | – |
| B4 | 0 / 2048 / 2048 / 2048 | 629 | +337.5 / +340.1 / +206.2 / -43.5 / +185.6 | +67.6 / +67.6 / +273.5 / +69.8 / +22.6 | 484840 / 508056 / 515088 | 3200 |
| B AS16 repeat | 0 / 2052 / 2052 / 2052 | 661 | +781.1 / +783.8 / +269.0 / -24.5 / +182.2 | -17.1 / -17.1 / +787.6 / +9.8 / +36.1 | 548580 / 566160 / 583116 | 29696 |
| Idle for B AS16 repeat | 0 / 2048 / 2048 / 2048 | 661 | +135.5 / +138.1 / +207.1 / -32.4 / +0.0 | +32.6 / +32.6 / +671.6 / +7.1 / +0.0 | 550884 / 551652 / 556204 | – |
| B AS1 repeat | 0 / 2052 / 2052 / 2052 | 660 | +681.5 / +691.1 / +262.1 / -46.3 / +227.4 | +17.1 / +17.1 / +781.6 / +17.9 / +18.1 | 505092 / 527764 / 541372 | 9524 |
| Idle for B AS1 repeat | 0 / 0 / 0 / 0 | 661 | +133.6 / +133.6 / -2.5 / +34.2 / +0.0 | +20.2 / +22.0 / +316.9 / +33.1 / +0.0 | 505984 / 506140 / 510588 | – |
| A1 | – | 782 | -9519.4 / -9515.2 / -3.0 / +12.5 / +35.0 | -855.9 / -855.9 / +251.0 / +49.9 / +65.5 | 520168 / 533200 / 248152 | 4208 |
| Idle for A1 | – | 783 | +0.3 / +0.4 / -2.3 / +1.6 / +0.0 | -380.0 / -377.0 / +482.4 / -26.6 / +0.0 | 518308 / 517884 / 511272 | – |
| A2 | – | 781 | -13064.6 / -13060.9 / -2.3 / -14.2 / +45.6 | -698.4 / -698.4 / +248.0 / -13.5 / +47.4 | 521168 / 534064 / 251792 | 4616 |
| B1 | – | 632 | -7794.8 / -7791.2 / -44.9 / +61.9 / +152.1 | -7269.7 / -7269.7 / -36.6 / -33.9 / +0.0 | 485360 / 506620 / 248636 | 7804 |
| Idle for B1 | – | 632 | +1.0 / +1.0 / +7.7 / -11.0 / +0.0 | -27389.0 / -27232.5 / +54.6 / -8.9 / +0.0 | 483892 / 483392 / 190528 | – |
| B2 | – | 632 | -3954.7 / -3951.8 / -45.6 / -70.3 / +67.8 | -12223.3 / -12223.0 / -34.0 / +7.7 / +0.0 | 486964 / 506124 / 248424 | 3820 |
| B purge | – | 629 | +394.2 / +394.2 / +19.6 / +63.1 / +120.5 | -541.2 / -540.3 / +51.6 / -57.2 / +0.0 | 483688 / 503716 / 504800 | 2364 |
| B AS16 | – | 670 | -5825.8 / -5820.4 / -68.1 / +49.4 / +481.5 | -8542.8 / -8542.8 / +20.3 / -14.0 / +0.0 | 553588 / 568252 / 330276 | 34860 |
| B AS1 | – | 664 | +683.5 / +684.4 / +9.4 / -30.0 / +196.1 | -15643.0 / -15635.1 / -4.1 / +25.1 / +23.7 | 505748 / 529164 / 271432 | 8760 |
| B retry 1 | – | 362 | +34.4 / +34.6 / -62.6 / +1.4 / +5.6 | -4950.7 / -4950.7 / +13.1 / -18.5 / +0.0 | 1194552 / 1194880 / 1101316 | 3460 |
| Idle for B retry 1 | – | 361 | -13.0 / -9.1 / -138.2 / -48.5 / +5.6 | -11212.3 / -11116.1 / +0.0 / +59.8 / +0.0 | 486356 / 485956 / 342600 | – |
| B retry 2 | – | 362 | +30.2 / +32.8 / -14.7 / -12.7 / +5.6 | +14.8 / +14.8 / +21.5 / +21.0 / +0.0 | 1194868 / 1195240 / 1195760 | 5552 |
| B reload | – | 120 | -17.7 / -7.8 / -233.7 / -74.7 / +26.0 | -7.4 / -7.4 / -0.1 / -60.9 / +0.0 | 484612 / 484312 / 483000 | 1108 |
| Idle for B reload | – | 119 | -5.8 / +0.5 / -241.5 / -7.1 / +0.0 | +0.0 / +0.0 / +0.0 / +57.5 / +0.0 | 486356 / 485944 / 485884 | – |
| SDL | – | 7 | +0.0 / +0.0 / -0.0 / +0.0 / +0.0 | +0.0 / +0.0 / +0.0 / +0.0 / +0.0 | 163004 / 163132 / 163132 | – |
| Canvas | – | 7 | +0.6 / +0.6 / -0.0 / +0.0 / +0.0 | +0.0 / +0.0 / +5.3 / +0.0 / +0.0 | 162700 / 164384 / 164420 | – |

All 33 measurement processes (14 return series, four retry series,
one reload series, two display controls and 12 idle runs) exited zero
with leak checking enabled and no sanitizer diagnostic. Three additional
launches rejected a malformed temporary table before measurement. The
local analysis output had overwritten the temporary input. Regenerating
it from the original snapshot and separating output paths resolved this.

Full idle runs by configuration and COUNT, with elapsed seconds and final
RSS release in KiB. The original B 100 run supplies both the reload and
retry 1 comparisons. A 110, A 200, AS16 110 and AS16 180 are extra
controls outside the slope table.

| Idle | COUNT | s | Release |
| --- | ---: | ---: | ---: |
| AS16 repeat | 190 | 687 | 41076 |
| B | 100 | 361 | 936 |
| B | 180 | 650 | 448 |
| A | 110 | 397 | 1672 |
| A | 200 | 722 | 96 |
| A | 230 | 830 | 1896 |
| AS1 repeat | 190 | 686 | 5464 |
| AS16 | 110 | 398 | 33816 |
| AS16 | 180 | 652 | 16796 |
| B repeat | 105 | 377 | 1720 |
| B repeat | 180 | 648 | 4408 |
| A repeat | 222 | 798 | 1728 |

The 448 separate plays and 128 attempts
in the four retry sessions each logged identity lane mapping and nonzero
non-silent blocks to virtual output. Generation restarted at one for each
new play and reached 32 in all four retry sessions. Idle matches differed
by less than three seconds in elapsed time. No physical input, speaker
output, hardware graphics or visual comparison was tested.

## Interpretation

The first wave demonstrates why a falling RSS is weak evidence of
cleanup. Even selection alone lost hundreds of MiB in one run. During
the drops, reading VmSwap from the running clients' proc status showed
182820 and 112952 KiB for B1 and B2, and 127904 and 173504 for A1 and
A2. These were spot checks, not synchronized corrections. Treat those
slopes as contaminated by paging. The two original A runs still show some late
allocator expansion despite opposite live slopes. They do not establish
a plateau for A.

A3 and A4 had zero Swap. RSS growth slowed from +159.2 and +204.8
KiB per return over 6–10 to +34.0 and +35.5 over 17–32. Allocator
size was flat late and live slopes differed in sign. These repeats
support slowing growth across both charts without proving a ceiling.

Retry 3 and 4 showed +14.9 and +15.0 KiB per late attempt versus
+0.1 in matched idle, with zero Swap and flat allocator size. This
small sustained drift is below both late B return slopes. The initial
purge run's +394.2 early slope was comparable to B3 and B4. Its late
fall is inconclusive without Swap. With zero Swap, periodic purge
still gave +380.9 early and +51.0 late. Releasing unused pages at
these boundaries did not eliminate the rise.

B3 and B4 reproduce #19's short-window signal (+148.8 and +248.0
KiB/return over 6–10). **Growth slowed but remained positive** over
17–32. RSS medians spanned only 700 and 1068 KiB there, with constant
Swap (1988 and 2048 KiB). Both RSS slopes matched anonymous PSS, while
file PSS rose faster than RSS. Live medians spanned 4514 and 4176 KiB,
larger than the resident signal. B4 in particular is compatible with
some live growth. The counters cannot distinguish reachable caches,
fragmentation and newly touched pages within existing mappings.

The first return accounted for 21980 and 23216 KiB of the total
30076 and 30248 KiB RSS increases. The allocator grew by 18756 and
19012 KiB from baseline to end. A final purge reclaimed about 3 MiB
in each run. This identifies a releasable component at exit, without
establishing how much of it accumulated during play. B idle alone
released 4408 KiB, more than either run. Releasing before
every sample group still left a 20028 KiB first-return step. Neither
selection reload alone nor 300 minimal Canvas lifetimes reproduced
the full pattern. Retry 2 kept a much larger working set on Result
but gained only 892 KiB RSS across attempts. Retry 1 also experienced
paging (86844 KiB VmSwap spot check). These contrasts do not isolate
full stage assets from song preparation, history or audio.

In the AS16 and AS1 repeats, Swap stayed at 2052 KiB throughout the
late returns. Reducing quarantine changed RSS even before play. The
final release dropped RSS by 29696 versus 9524 KiB. This supports
sanitizer retention as a contributor to absolute footprint. AS16 idle
alone released 41076 KiB, so this effect does not require play. It cannot
explain all growth under standalone LSan, which also replaces malloc.

No client leak was confirmed. Exit checks miss reachable growth and
these probes exclude server and GPU memory. For [#48](https://github.com/izu-san/septone/issues/48)
keep the sustained-play gate open. Track swap alongside RSS and live
allocations, compare like screens after warm-up, and extend beyond 32
returns with full songs, varied media, quick retries and hardware
presentation. These short failures neither establish a long-run ceiling
nor predict an unsanitized build's footprint.
