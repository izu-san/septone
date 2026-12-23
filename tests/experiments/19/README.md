# X11 session memory (#19)

Measured on 2026-12-23 at `4ea6e68689fee594b6a92dc9cb6db55451ddbfdf`.
The window premise in [#19](https://github.com/izu-san/septone/issues/19)
has changed. `run_window` keeps one SDL window and selection renderer.
`play::run` passes that window's XID to a new rendering thread for each
Decide, Game and Result generation. Each stage's Canvas opens an XCB
connection and finishes its Cairo device before disconnecting. A retry
skips Decide and can retain prepared audio. Compare like screens within
one process.

## Initial observations

No confirmed client leak. All seven initial processes returned to or stayed on
selection and quit without an exit-time LeakSanitizer report or other
sanitizer diagnostic. No production change was indicated.

These return samples include reload time in the 500 ms wait and may
capture different phases of selection. Use the follow-up below for
comparisons after selection has resumed. Each cell gives **first / range of all later samples / last** in KiB.
For selection and cycles, start at the highlighted chart before play.
For retries, start at the first Result and compare subsequent Results
within that session. A and B use different charts and renderer settings
(see below), so their absolute sizes cannot isolate a renderer effect.

| Run | Live heap | Resident memory |
| --- | --- | --- |
| A, selection × 180 intervals | 378724 / 375136–380530 / 379261 | 589852 / 592660–596660 / 596636 |
| A, 10 returns | 403119 / 374558–405896 / 381657 | 610876 / 604224–645204 / 622864 |
| A, 9 retries | 582449 / 582411–582700 / 582411 | 818640 / 818356–824832 / 823088 |
| B, selection × 90 intervals | 338468 / 333983–339280 / 335227 | 536620 / 539372–544756 / 544692 |
| B, 6 returns | 360921 / 338807–369412 / 343189 | 559164 / 575416–607576 / 584480 |
| B, 6 returns, fixed banks | 346598 / 344869–348914 / 345692 | 544628 / 576880–588072 / 586360 |
| B, 5 retries | 1027785 / 1027701–1027808 / 1027808 | 1278944 / 1284144–1290332 / 1290332 |

- Selection RSS rose during warm-up. In A it was already 596356 KiB by
  interval 100. Returns showed a wider spread. In B the live heap fell
  from 369412 to 338807 KiB between returns 4 and 5. Fixing the scene
  sound banks narrowed the spread, consistent with selection music
  reloading different assets on each return. With fixed banks, RSS rose
  by 32252 KiB on the first return and another 9480 KiB net over the
  next five. The source of this residual rise remains uncertain.
- Retry Result samples retained the song and stayed within 1 MiB of
  their initial live heap. B retry RSS ended at its maximum, up 11388 KiB.
  These samples alone establish no RSS plateau for returns or retries.

## Fixed-bank follow-up

Start the 500 ms wait **after** the first successful restored selection
refresh. Use one music and effect set, fresh processes and the same
charts. Collect proportional set size (PSS) from `/proc/self/smaps_rollup`
as well. Unlike RSS, PSS divides shared pages among processes. Some runs
overlapped, so changes in file PSS may reflect other processes starting
or exiting. Live heap omits direct mappings. LSan cannot rule out growing
reachable caches.

All five follow-ups exited 0 with no sanitizer diagnostics. The table
summarizes the second half of each run in KiB. RSS also shows the first
sample before warm-up and the final sample. The slope is an ordinary
least-squares fit to the indicated late samples per interval, return or
attempt. Shared-memory PSS stayed at 2868 KiB in those windows. The last
run reduced ASan quarantine from 16 to 1 MiB with leak detection still on.

| Run and late window | Live heap | RSS first / late / last | RSS slope | Anonymous PSS | File PSS |
| --- | --- | --- | --- | --- | --- |
| B selection, 241–480 | 342105–347367 | 545144 / 553708–554332 / 554280 | +1.3 | 444876–445500 | 11773–23045 |
| A returns, 6–10 | 380303–385360 | 579120 / 605200–611652 / 608648 | +1329.6 | 492816–499268 | 10968–18076 |
| B returns, 9–16 | 345109–350169 | 543212 / 584892–593828 / 586180 | -1217.2 | 465568–474504 | 16627–39604 |
| B Results, 9–16 | 1032373–1032435 | 1285424 / 1293896–1300180 / 1298160 | +255.2 | 1174656–1180936 | 12139–20901 |
| B returns, 6–10 (1 MiB) | 347633–350148 | 502596 / 544776–546124 / 546104 | +302.4 | 425324–426672 | 29448–72796 |

The initial RSS increase reproduced. For B, the first return added
32460 KiB, while the last eight Result samples in the retry process
spanned only 62 KiB of live heap. A's late return heap varied by about
5 MiB, enough to mask growth of hundreds of KiB per cycle. Treat the
late slopes as descriptive. They include fluctuations in anonymous pages
and may include allocator retention. They cannot prove a plateau or identify a leak.
B Results also showed a positive late RSS slope (+255.2 KiB per attempt).
Neither a retry plateau nor a return plateau was established. Retries
used single samples with ASan only. Consider the A return run (16 MiB)
and the B return run with a 1 MiB quarantine. Both had positive late slopes in just five samples. Selection
alone varied by 5262 KiB in live heap, comparable with the entire late
return spread. A single sample after each refresh is sensitive to this
variation.

A disposable positive control lost a 19319-byte array in a joined thread
before entering selection. The same isolated quit path reported exactly
one 19319-byte leak and exited 1 under ASan. Repeating this check with
standalone LSan (default runtime options, `LSAN_OPTIONS` unset) reported
the same leak and exited 23. The original seven logs cover shutdown
but individual exit codes were not retained for all of them.

## Repeated samples per return

To reduce sensitivity to sampling time, use `MODE=m COUNT=10` with the
same fixed banks. Sample at 500 ms intervals seven times per selection
visit, including before play. Take the median of each metric separately
within each visit. Repeat with standalone `-fsanitize=leak` in place of
`-fsanitize=address,undefined` to remove ASan instrumentation while
keeping leak detection enabled. All four processes exited 0 without a
leak report.

Each cell gives **before play / first return / tenth return** in KiB and
the fitted slope over returns 6–10 in KiB per return in parentheses.

| Run | Live heap | RSS | Anonymous PSS |
| --- | --- | --- | --- |
| A ASan | 380108 / 383510 / 383739 (-57.2) | 585548 / 596440 / 610832 (+154.0) | 476416 / 484328 / 498720 (+154.0) |
| A LSan only | 385472 / 388033 / 385547 (-122.1) | 520900 / 535808 / 538900 (+270.4) | 415140 / 427140 / 430232 (+270.4) |
| B ASan | 344586 / 349199 / 349618 (+365.7) | 548632 / 573128 / 586364 (+193.2) | 439876 / 454060 / 467296 (+193.2) |
| B LSan only | 351132 / 351580 / 350888 (-389.7) | 483704 / 507132 / 511892 (+153.2) | 378352 / 391600 / 396360 (+153.2) |

To check selection warm-up, repeat each configuration with `MODE=s`
and `COUNT=76`. Group the 77 consecutive samples into 11 blocks of
seven. Fit the same slope to the RSS medians of blocks 6–10 (zero-based).
All four selection controls exited 0 without leak reports. In table order
the slopes were +88.8, +0.4, +565.2 and +1.2 KiB per block. These match the number
of selection samples only. They omit time spent playing and reloading.
The return slopes below include any warm-up and do not measure the
causal effect of play. B ASan selection alone rose faster than its
return series in this window. Both standalone LSan selection slopes
were close to zero.

All four late RSS slopes in the median return runs were positive (+153 to +270 KiB per return)
and matched the anonymous PSS slopes. The live heap slopes varied in
sign. Removing ASan reduced the rise from first to tenth return on both
charts but did not eliminate it. This is evidence of residual resident
growth over the measured interval. It does not establish indefinite
growth, a plateau or a client allocation that should have been freed.
In particular, the longer single-sample B series had a negative late
slope and finished at 586180 KiB, close to the B ASan median of
586364 KiB after ten returns.

Standalone LSan still intercepts allocations. Neither build estimates
a normal release build's absolute footprint. These short series cannot
exclude slower growth or attribute all retained pages to one owner.

## Reproduction

Use a disposable copy of the source tree. Keep this opt-in experiment
out of CI. Follow [desktop protection](../../../AGENTS.md) before launching
any process in the test tree.

- CachyOS x86_64, Linux 7.3.9, Clang 23.1.7, SDL 3.4.22, Cairo 1.18.6,
  XCB 1.17.0, PipeWire 1.6.12. Build the client with CMake/Ninja, tests
  disabled, `-O1 -gline-tables-only -fsanitize=address,undefined -fno-omit-frame-pointer`
  and `ASAN_OPTIONS=detect_leaks=1:quarantine_size_mb=16`. No suppressions.
- Each process tree used Bubblewrap with all namespaces unshared, an empty
  environment populated only for the test, private proc, dev, tmp and run,
  read-only system files, builds and assets. The mount and namespace
  checks passed. Separate network namespaces blocked host abstract and
  TCP sockets. Neither host display sockets nor the host runtime or bus
  were mounted. Private dev had no input, uinput or GPU devices.
  No X11 case was skipped. Host Wayland and NVIDIA were excluded to
  preserve desktop isolation.
  Start Xvfb 26.1.0 inside isolation (1280×720×24, TCP disabled), a private
  session bus, PipeWire and WirePlumber with a stereo null sink. Limit each
  run to 420 seconds. Use Mesa software rendering. Set `SDL_RENDER_DRIVER`
  to `software` (A) or `opengl` (B, `LP_NUM_THREADS=2`).
- Run the normal `--skin … --tables … --play …` path with a writable temporary
  one-row TSV from the local table snapshot and fresh temporary history and
  settings. A used one seven-key BME, B one seven-key BMS. Use unmodified
  Luxe Flat selection and Decide, WMII FHD 7-key AC play and Result.
  Chart file sizes were 23671 and 68880 bytes respectively.
  Choose charts with early notes. Set `editor.active.view.gauge = 5` (Hazard)
  before selection music starts. Send no lane hits. Verify each first miss
  ends playback, with non-silent blocks submitted to the virtual output.
- In a clean disposable copy of the measured revision apply
  [client.patch](client.patch) with `git apply --unidiff-zero` before
  building. The patch is line-specific. It preserves the follow-up hooks
  with parameter, statm, PSS and event error checks. Supply `MODE=s`
  for selection, `c` for returns or `r` for retries and set `COUNT`
  to intervals, returns or total attempts respectively (1–1000).
  Single-sample follow-up A returns used `MODE=a`, an alias of `c` in the client.
  The repeated-sample runs used the retained patch. Applying it to a
  fresh checkout and rebuilding also passed smoke runs of `s` (three
  intervals), `c` (two returns) and `r` (two attempts), all exit 0.
  The patch simulates input and writes temporary player data. Run only
  inside the isolated environment with a timeout.
- Instrument the top of the selection loop in `src/window.cpp`. Every 500 ms
  push a synthetic SDL key-down for `keys[Open]` until a chart is highlighted.
  Sample there. For selection alone, leave the cursor still and repeat the
  sample every 500 ms. For cycles and retries, push Open to start. Reset
  the deadline after refreshing selection (before reloading selection
  music in the initial series). Push SDL quit at the final selection sample.
- In `src/session.cpp`, immediately before `attempt.flow.advance`, sample
  once when Result has `s.skin.us > attempt.flow.timing.input` and
  `attempt.flow.fade < 0`. Simulate releases of Key7 and Open through
  `attempt.flow.edge`, then press Key7 for same-layout retry or Open to
  return (keyboard source, current `now`). Check generation numbers and
  mapping in the client log. Count attempts including the initial play.
  For the fixed-bank check set `SEPTONE_BGM` and `SEPTONE_SOUND` to single
  set directories containing the selection music and clear cue respectively.
- At both sample points read RSS from field two of `/proc/self/statm`
  (4 KiB pages) and live allocated bytes from
  `__sanitizer_get_current_allocated_bytes()`. Capture stderr through normal
  shutdown. RSS includes sanitizer overhead and cached pages. Neither
  metric measures X server memory or GPU allocations.

## Controls

Build [control.cpp](control.cpp) with the same sanitizer flags. Extract
only the Canvas code through `present` from the measured revision.
These commands assume the measured revision as the working directory,
`experiment` pointing here and `out` pointing to a disposable build directory.

```sh
sed -n '/^using Surface =/,/^  void box/{ /namespace fs/d; /void box/d; p; }' src/stage.cpp > "$out/canvas.inc"
echo '};' >> "$out/canvas.inc"
clang++ -std=c++23 -O1 -gline-tables-only -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$out" "$experiment/control.cpp" -o "$out/control" $(pkg-config --cflags --libs sdl3 cairo-xcb xcb)
```

In isolation pass `sdl` or `canvas` and select the video and render drivers
with `SDL_VIDEO_DRIVER` and `SDL_RENDER_DRIVER`. Initialize SDL video and
joystick, create one
960×540 window and renderer, one XRGB8888 surface and one streaming texture
of that size. Poll events and upload, render and present 20 frames per
batch. Sample after batch zero and each of 100 further batches. Destroy
surface, texture, renderer and window, then call SDL_Quit. For the last two rows
insert three sequential joined threads before each further batch. Each
constructs the revision's `Canvas` from `src/stage.cpp` with the window XID
and size, presents once and destroys it (300 stage lifetimes). Dummy has
no XID, so only the SDL portion applies. No skins, audio streams or charts
in these controls. All five exited zero without LSan reports.

| Video / renderer | Live KiB at 0 / 50 / 100 | RSS KiB at 0 / 50 / 100 |
| --- | --- | --- |
| Dummy / software | 6283 / 6283 / 6283 | 35416 / 36120 / 36756 |
| X11 / software | 62479 / 62479 / 62479 | 194464 / 209676 / 209676 |
| X11 / OpenGL | 58422 / 58422 / 58422 | 186036 / 198856 / 198856 |
| X11 / software + Canvas | 62479 / 62483 / 62482 | 191756 / 197616 / 187784 |
| X11 / OpenGL + Canvas | 58423 / 58427 / 58426 | 189820 / 194576 / 194628 |

X11 already has a larger footprint at the first SDL sample. With Canvas
the live heap was 3–4 KiB above baseline at batches 50 and 100.
Even dummy RSS increased with constant live heap. These
controls isolate display setup and stage churn but cannot attribute the
client's remaining RSS variation to a specific library.

## Limits

This probes short failed plays and Result retries on two charts. It cannot
exclude slow leaks, other chart or media paths, full clears, quick retries,
course results or hardware-specific behavior. No physical input, speaker
output or visual fidelity check was involved. The historical NVIDIA Wayland
exit reports in #19 remain unresolved. Neither the display backend nor the
window lifecycle matches that experiment.
