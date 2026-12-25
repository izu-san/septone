# Song previews and playback levels (#124)

WindowAudio follows the highlighted chart path and digest in selection. Immediately invalidate on
change (including folders), settings, launch or exit. Stop by the next mix block. After 350 ms
stable, PreviewWorker takes the latest request only. One worker parses and decodes. Cancellation
is checked between files, during resampling and offline mixing. Discard late results even on
A/B/A. Launch does not join. Shutdown requests stop then joins (filesystem calls can delay exit).
Main swaps vectors and resets the cursor under the existing PipeWire thread loop lock (device.hpp
does not request RT_PROCESS), with all reclamation outside. No callback I/O, allocation or waits.

Use BMS #PREVIEW or bmson info.preview_music then local preview.wav/ogg/flac/mp3 (Resolver
containment and case fallback), then scheduled BGM and keys from the first playable event.
Skip invalid candidates. Limit each file to 256 MiB of input for audition, dedicated previews to
15 seconds at 48 kHz and generated source PCM to 256 MiB. Limit generated mixing to 64 million
stereo frame additions. Decode only the first 15 seconds of each source and skip over-budget layers. Keep two stereo stems for up to 15 seconds. Dedicated audio is music.
Sounds pauses Select for one audition and resumes it on completion or cancellation. Failure leaves
Select available. Effects include other system cues. System trim only affects system assets.

Engine applies independent music and key gain, including autoplay, and a common chart factor
before master. Estimate scheduled stereo RMS offline every millisecond over up to ten minutes,
ignoring near silence (below 0.001), target 0.10 with maximum 4x boost and sampled peak ceiling
0.85. Fall back to unity for silence or excess work. Analyze audition stems over their own duration.
Use a soft knee above 0.9 after master on each output. Separate streams cannot control host mixing.
Keep existing 512 voices and scheduling, verify event frames, retry and callback progress under stalls.

Settings Options owns master, music, keys, effects (0 to 100 by tens, default 100) and chart
normalization (off). Store nondefault mix fields as a named optional group in the same profile.
F2 Playback provides keyboard access with Enter, including effects and normalization absent from
the skin. Reuse the Prism page and immediate save rules. No overlay.

Luxe_Flat default_modebotton parts.lua exposes horizontal sliders 17–19 (range 200), graphs and
numbers 57–59 for master, keys and music under flg2 and timer2.on. Septone preview/selection.lua
formerly only drew static knobs. Bind resolved geometry and values, accept left drag only on visible
controls. Commit last value at release or interruption, keeping session settings with the existing
warning on failure. Check hidden, opening, settled and dismissed frames, restart, malformed media,
rapid movement and scene changes with fixtures, original skins and isolated output.

Sounds is the scene mixer. It plays Select while pending and on failure, and pauses it only
during actual chart preview playback. Start generation at the earliest scheduled audible clip
including backing tracks. Decode in 4096-frame chunks after checking the PCM budget before
allocation. Session preparation fixes normalization before autoplay scheduling with a 64 million
sample work cap. Entering F2 cancels the audition. Live skin edits snap to tens without restart.
