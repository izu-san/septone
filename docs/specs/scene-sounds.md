# Scene sounds (#66)

Compare beatoraja e58f5f889784d3efd5891bb98b1e1615f5faed30
under src/bms/player/beatoraja. Use SystemSoundManager, AudioConfig,
audio/AudioDriver, select/{PreviewMusicProcessor,BarRenderer,BarManager,
MusicSelectInputProcessor}, skin/property/EventFactory, decide/MusicDecide,
play/BMSPlayer and result/MusicResult as event oracles.

For the playable single-song route, pick a random set per root on selection
entry (recursive select or clear marker, skip symlink directories).
SEPTONE_BGM and SEPTONE_SOUND override SKIN_ROOT/Luxe_Flat/bgm and
SKIN_ROOT/Luxe_Flat/sound. Fall back per file to defaultsound in the working
directory. Try wav, flac, ogg, mp3 in order. Missing or invalid clips are
silent. SEPTONE_SYSTEM_VOLUME is a percentage (default 50), scaled by master
volume. SEPTONE_LOOP_RESULT=1 enables result looping (off by default).
See [song previews](audition.md). No course cues, device selection or latency measurement.

- Loop select until leaving selection. Overlay scratch on moves, f-open
  and f-close on folder navigation, o-open on the first panel and o-close
  on final release, o-change on supported option actions.
- Stop select before Decide. Play decide once on scene preparation and
  playready once on READY. Cancellation returns to selection. Stop chart
  audio before playstop on premature active play exit or gauge stop.
  No playstop on preload cancellation or natural finish.
- Start clear or fail from the final lamp on result entry. At fade start
  interrupt either only if resultclose exists and then play that once.
  Stop all result voices on exit including both retry choices. Retry
  skips Decide. Let one-shots overlap. Drop menu voices on bank replacement
  and all voices at shutdown.
- Publish at logical transitions on the event thread. Mix at the next
  callback independently of drawing using immutable predecoded stereo
  PCM at 48 kHz on a dedicated PipeWire stream. Exclude callbacks
  during bank swaps and join at shutdown.
  Bound voices and queue, protect loops against effect floods and ensure
  stop commands survive overflow. Optional sound failure must allow play.
  Keep chart presentation and input clocks unchanged.

Check synthetic PCM and local sets, missing assets, gain, interruption,
repeated transitions, cancellation, both retries, overflow and silence
after shutdown. Correlate with #82 scene checkpoints and compare callback
output during stalled drawing. Check chart BGM and key offsets separately.

## Boundaries and checks

Use the #82 fixture without song previews. Selection dispatch runs on the SDL
thread, so drawing can delay dispatch. Measure from the accepted action,
not physical input. Play and result use the monotonic event pump independent
of the renderer after scene preparation. Publish in the same transition
before the next draw or wait. The first callback observing publication must
mix from frame zero (including encoded silence). A later stop before that
callback supersedes the start. Join chart callbacks before playstop. Already
submitted device buffers may drain, outside this timing comparison.

Use a latest-state mailbox with a revision for select, result and silence.
Give decide, ready and stop independent slots. Limit overlapping menu
effects to 32, discard excess bursts and invalidate queued menu effects
when leaving. No waits for callback acknowledgement on disconnect.
Load on the main thread before selection starts, at most 256 MiB decoded
per bank. Keep the old stream running during preparation. Preserve
active transition tails and the pending stop across a live swap. Discard
all pending cues when restarting an unavailable output. Use a single-set
root for reproducibility. First
regular file wins even if corrupt, but only decoded resultclose interrupts.
Invalid percentages use 50. Multiply by live master percent and clamp
the sum per channel to [-1,1]. These bounds and master scaling are native.

Each repeat step scratches, only successful folder changes sound, switching
between active panels is silent, and clamped no-op duration changes are
silent. On Leave during active playback before all heads resolve, stop
chart then playstop once. No second stop during close or after all heads.
Gauge stop also fires once before quick retry or result. Result key 7
retains placement and key 5 rerolls. Both stop result, retain the bank
and re-enter loading with one new READY cue.

## Reproduction

Run the SceneSounds tests, Stage.ReferenceCueBoundaries and
Stage.StalledRendererPreservesMixAndJudgment. For an isolated device check,
use a private Xvfb, session bus and PipeWire null sink in a network and
filesystem namespace with synthetic input only. Record both monitor ports
at 48 kHz. Use 250 ms mono sine waves at amplitude 10000 in signed 16-bit
PCM. Assign 400 through 1600 Hz in steps of 100 to select, clear, fail,
resultclose, decide, playready, playstop, scratch, f-open, f-close, o-open,
o-close and o-change respectively. Enable result looping. Check 20 ms
spectra against the expected peak of 5000 and check silence between cues.

Use the [frame route](../../tests/reference/frames/route.py) and eight-tap
chart. Navigate folders, move both ways, change options and cancel Decide
after 700 ms. Confirm again, miss all notes, then hold 7, 5 and 1 through
successive result fades. Expect three READY, fail and close sequences
without intervening Decide. Repeat with Hazard for early failure and a
one-note seven-key chart on Hard for clear. Repeat with the installed
packs and no overrides. Keep recordings private.
