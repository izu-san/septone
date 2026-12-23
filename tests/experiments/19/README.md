# X11 session memory (#19)

Measured on 2026-12-23 at `4ea6e68689fee594b6a92dc9cb6db55451ddbfdf`.
The window premise in [#19](https://github.com/izu-san/septone/issues/19)
has changed. `run_window` keeps one SDL window and selection renderer.
`play::run` passes that window's XID to a new rendering thread for each
Decide, Game and Result generation. Each stage's Canvas opens an XCB
connection and finishes its Cairo device before disconnecting. A retry
skips Decide and can retain prepared audio. Compare like screens within
one process.

## Observations

No confirmed client leak. All seven processes returned to or stayed on
selection and quit without an exit-time LeakSanitizer report or other
sanitizer diagnostic. No production change was indicated.

Each cell gives **first / range of all later samples / last** in KiB.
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
  their initial live heap. RSS could still finish higher. The short
  runs do not establish an upper bound on resident memory.

## Reproduction

Use a disposable build outside the source tree. Keep this opt-in experiment
out of CI. Follow [desktop protection](../../../AGENTS.md) before launching
any process in the test tree.

- CachyOS x86_64, Linux 7.3.9, Clang 23.1.7, SDL 3.4.22, Cairo 1.18.6,
  XCB 1.17.0, PipeWire 1.6.12. Build the client with CMake/Ninja, tests
  disabled, `-O1 -gline-tables-only -fsanitize=address,undefined -fno-omit-frame-pointer`
  and `ASAN_OPTIONS=detect_leaks=1:quarantine_size_mb=16`. No suppressions.
- Each process tree used Bubblewrap with all namespaces unshared, an empty
  environment populated only for the test, private proc, dev, tmp and run,
  read-only system files, builds and assets. Verify distinct network and PID
  namespaces, no host sockets, runtime, bus, input devices or GPU access.
  Start Xvfb 26.1.0 inside isolation (1280×720×24, TCP disabled), a private
  session bus, PipeWire and WirePlumber with a stereo null sink. Limit each
  run to 420 seconds. Use Mesa software rendering. Set `SDL_RENDER_DRIVER`
  to `software` (A) or `opengl` (B, `LP_NUM_THREADS=2`).
- Run the normal `--skin … --tables … --play …` path with a writable temporary
  one-row TSV from the local table snapshot and fresh temporary history and
  settings. A used one seven-key BME, B one seven-key BMS. Use unmodified
  Luxe Flat selection and Decide, WMII FHD 7-key AC play and Result.
  Choose charts with early notes. Set `editor.active.view.gauge = 5` (Hazard)
  before selection music starts. Send no lane hits. Verify each first miss
  ends playback, with non-silent blocks submitted to the virtual output.
- Instrument the top of the selection loop in `src/window.cpp`. Every 500 ms
  push a synthetic SDL key-down for `keys[Open]` until a chart is highlighted.
  Sample there. For selection alone, leave the cursor still and repeat the
  sample every 500 ms. For cycles and retries, push Open to start. Reset
  the sampling deadline to 500 ms after each play return before reloading
  selection music. Push SDL quit at the final selection sample.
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

Use the same sanitizers. Initialize SDL video and joystick, create one
960×540 window and renderer, one XRGB8888 surface and one streaming texture
of that size. Poll events and upload, render and present 20 frames per
batch. Sample after batch zero and each of 100 further batches. Destroy
surface, texture, renderer and window, then call SDL_Quit. For the last row
insert three sequential joined threads before each further batch. Each
constructs the revision's `Canvas` from `src/stage.cpp` with the window XID
and size, presents once and destroys it (300 stage lifetimes). Dummy has
no XID, so only the SDL portion applies. No skins, audio streams or charts
in these controls. All four exited zero without LSan reports.

| Video / renderer | Live KiB at 0 / 50 / 100 | RSS KiB at 0 / 50 / 100 |
| --- | --- | --- |
| Dummy / software | 6283 / 6283 / 6283 | 33324 / 34112 / 34832 |
| X11 / software | 62479 / 62479 / 62479 | 189564 / 204812 / 204812 |
| X11 / OpenGL | 58422 / 58422 / 58422 | 188244 / 201056 / 201056 |
| X11 / OpenGL + Canvas | 58422 / 58426 / 58426 | 185528 / 190400 / 190540 |

X11 already has a larger footprint at the first SDL sample. Adding Canvas
cost about 4 KiB of live heap on the first batch and no further change at
KiB resolution. Even dummy RSS increased with constant live heap. These
controls isolate display setup and stage churn but cannot attribute the
client's remaining RSS variation to a specific library.

## Limits

This probes short failed plays and Result retries on two charts. It cannot
exclude slow leaks, other chart or media paths, full clears, quick retries,
course results or hardware-specific behavior. No physical input, speaker
output or visual fidelity check was involved. The historical NVIDIA Wayland
exit reports in #19 remain unresolved. Neither the display backend nor the
window lifecycle matches that experiment.
