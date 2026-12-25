# Septone

Septone is a personal BMS client for Linux written in C++23. Its first goal is to reproduce beatoraja’s local 1P seven-key play in C++ with unmodified skins.

Run the client without arguments for daily play. You can also preview a local Lua song selection skin with sample entries.

## Confirmed requirements

Existing beatoraja skins must work without manual edits or conversion.

The compatibility target covers 1P seven-key play, including judgments, gauges and long notes (LN). Score history starts fresh.

Required features include difficulty tables, randomization, gauges, judgments, background animations (BGA), score history and grade courses. Personal bot rivals follow seven-key compatibility and grade courses. Complete hardware qualification before the first daily practice release. The [client design](docs/client-design.md) describes the scope and deferred features.

## Development environment

The initial environment runs CachyOS x86_64 with Wayland and PipeWire on a Core i9-13900K and GeForce RTX 4090.

### Build and launch on Linux

Use Python 3.11+, Clang with a C++23 standard library, CMake 3.25 or newer, Ninja, SQLite 3.24+, nlohmann_json 3.11+, SDL 3.2 or newer, Lua 5.4 or 5.5, libpng, PipeWire, libsndfile, XCB, Cairo with XCB, FFmpeg (libavformat, libavcodec, libavutil, libswscale), pkg-config, FreeType, HarfBuzz, Fontconfig, Noto CJK and GoogleTest. The CachyOS build was tested with Clang 23.1.7, CMake 4.5.2, Ninja 1.13.2, SDL 3.4.22 and GoogleTest 1.18.0.

On CachyOS, install the development packages with `sudo pacman -S --needed gcc clang cmake ninja nlohmann-json sqlite sdl3 pipewire libsndfile libglvnd libx11 mesa libxcb cairo ffmpeg gtest lua libpng pkgconf freetype2 harfbuzz fontconfig noto-fonts-cjk ttf-dejavu`. The [Linux workflow](.github/workflows/linux.yml) lists the equivalent Ubuntu 26.04 packages.

From the root of a clean checkout, run

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
./build/linux/septone
```

### Set up daily play

Use X11 or XWayland with PipeWire. On first launch, check the selection entry, [table snapshot](#browse-sp-tables) and play skin root. Supply your own trusted files. The root must contain Luxe_Flat and WMII_FHD as in the [play command](#play-one-song) below. Only use trusted skins because they run scripts.

Use Up and Down to choose a path. Type to append, Backspace to erase or Delete to clear the field. Enter saves and opens selection. F10 uses the paths once and Escape quits. On later launches Septone opens selection with the saved paths and your existing settings. Missing files bring you back to setup.

Press **F6** in setup or daily selection to [manage the library](docs/specs/library.md). Use an absolute `tables.tsv` path in a private directory. Keep Python 3.11+ on PATH and the build directory in place. F1 adds an absolute song folder and F2 adds a custom HTTPS header JSON URL. Type or paste with Ctrl+V and press Enter. Select with Up or Down, move a custom table with Left or Right and unregister with Delete. The 16 built-in sources stay first. Files remain on disk.

Use F5 to apply and rescan offline or F10 to apply and refresh online. Failed feeds use cached data when available. Escape returns to setup and discards unapplied edits. Launch again with Enter or F10. Open **Local songs** to browse all indexed charts by folder and filename. If interrupted, apply again to rebuild from the saved registrations.

To choose different paths, move `launch.conf` aside next to `settings.conf` in `$XDG_CONFIG_HOME/septone` (default `~/.config/septone`) and restart. If the launch file cannot be read, Enter launches once and leaves it intact. Explicit command lines bypass [daily launch](docs/specs/daily-launch.md) and leave those paths unchanged.

In a chart list, press **F3** or click the search box to [search, sort and filter](docs/specs/selection-actions.md#chart-queries-123). Type a title or artist, optionally preceded by filters such as `#unplayed #scratch #noln`. Use Left and Right to change the sort. Enter applies, Escape cancels and Delete clears all filters and restores the original order.

### Preview a selection skin

Run `./build/linux/septone --skin /path/to/skin/Luxe_Flat/music_select.luaskin` with your own trusted local copy. Keep the folder name and contents intact while running. The preview only reads the skin tree. Texture caches stay in memory and Lua log output is discarded. Scripts run on the main thread without CPU or memory isolation.

Press Down twice to cycle through the two mixed-script songs and the Favorites folder. Check that the chart panel changes to a folder count panel. Up reverses the selection. Errors and unsupported calls go to standard error. The [preview specification](docs/specs/selection-preview.md) covers the supported subset. Expect static PNGs and [single-line text](docs/specs/skin-text.md) with system font fallback for bitmap fonts, partial panels and no sound.

## Proposed first checks

1. Use an existing local development skin as a temporary fixture.
2. Open the skin read-only in its original location and display the song selection screen.
3. Play one song from a difficulty table. Verify result persistence, retry with the same lane layout, and restoration of the selection position.

There are no plans to benchmark clients against each other. Investigate Septone if latency, audio dropouts, or rendering stutters become noticeable during regular play.

## Design documents

- [Feature inventory and client design](docs/client-design.md)
- [Prism design guide for native UI](docs/development/prism.md)
- [C++23 rationale and runtime architecture](docs/native-architecture.md)
- [Comparison of existing BMS clients](docs/bms-client-comparison.md)

## License

Septone's source code and documentation are licensed under the [GNU General Public License, version 3 only](LICENSE) (`GPL-3.0-only`).

Third-party libraries, skins, charts, music, and videos remain subject to their respective licenses.

## Development roadmap

Use beatoraja as the reference for player controls, scene transitions, skins and rules. Preserve device configuration and saved records. Native optimizations should improve measured performance while keeping player-visible behavior consistent. Start original features after the seven-key client and grade courses pass their checks.

Milestone numbers identify workstreams. After M5 and M7, follow the [daily play sequence](#daily-play-sequence) through M8 and M9 before completing M6.

| Milestone | Completion check |
|---|---|
| [M1 · Song selection](https://github.com/izu-san/septone/milestone/1) | Select a local chart from a difficulty table through an unmodified skin. |
| [M2 · Play, save and retry](https://github.com/izu-san/septone/milestone/2) | Finish a single song with BGA, retry and recover saved results after restart. |
| [M3 · Settings and IIDX controllers](https://github.com/izu-san/septone/milestone/5) | Restore bindings and calibration, then complete the controller-only route with isolated hardware evidence in [#40](https://github.com/izu-san/septone/issues/40). |
| [M4 · Chart rules and practice options](https://github.com/izu-san/septone/milestone/6) | Verify chart rules, gauges, speed, cover, lift and timing adjustments across retries and restarts. |
| [M5 · Beatoraja compatibility](https://github.com/izu-san/septone/milestone/8) | Resolve seven-key differences and verify the complete route in [#74](https://github.com/izu-san/septone/issues/74). |
| [M6 · Low-latency audio and sustained play](https://github.com/izu-san/septone/milestone/7) | Measure memory use, audio latency and 144 Hz presentation during sustained play with ordinary songs and retries in [#48](https://github.com/izu-san/septone/issues/48). |
| [M7 · Grade courses](https://github.com/izu-san/septone/milestone/4) | Enforce course constraints and verify separate records and course results in [#12](https://github.com/izu-san/septone/issues/12). |
| [M8 · Personal bot rivals](https://github.com/izu-san/septone/milestone/3) | Generate stable targets in [#9](https://github.com/izu-san/septone/issues/9) and preserve past match outcomes in [#10](https://github.com/izu-san/septone/issues/10). |
| [M9 · Daily play and OBS overlay](https://github.com/izu-san/septone/milestone/9) | Launch with saved settings, manage songs and skins, find and preview a chart, then verify radar, BPM warnings and the optional OBS overlay. |

### Daily play sequence

1. [#10](https://github.com/izu-san/septone/issues/10) Complete fixed single-song rival matches.
2. [#118](https://github.com/izu-san/septone/issues/118) Add optional Hibiki-style rival rotation.
3. [#119](https://github.com/izu-san/septone/issues/119) Configure the monitor, resolution, fullscreen mode and frame pacing.
4. [#120](https://github.com/izu-san/septone/issues/120) Launch without arguments and restore saved preferences.
5. [#121](https://github.com/izu-san/septone/issues/121) Manage song folders and difficulty tables in the client.
6. [#122](https://github.com/izu-san/septone/issues/122) Change and preview skins without restarting.
7. [#123](https://github.com/izu-san/septone/issues/123) Search, sort and filter songs.
8. [#124](https://github.com/izu-san/septone/issues/124) Preview songs and adjust audio levels.
9. [#125](https://github.com/izu-san/septone/issues/125) Show chart and player radar and upcoming BPM changes.
10. [#126](https://github.com/izu-san/septone/issues/126) Provide local OBS browser sources for live play and history.
11. [#48](https://github.com/izu-san/septone/issues/48) Verify sustained play, retries and recovery on hardware. Include [audio latency](https://github.com/izu-san/septone/issues/109) and [144 Hz presentation](https://github.com/izu-san/septone/issues/114).

### Seven-key compatibility work

Start with [reference traces](https://github.com/izu-san/septone/issues/62) for the pinned beatoraja revision. Compare observable results across identical charts, inputs and settings. Keep the JVM out of the installed client.

- **Skins and sound** — [JSON and Lua evaluation](https://github.com/izu-san/septone/issues/63), [selection and Decide](https://github.com/izu-san/septone/issues/64), [play and results](https://github.com/izu-san/septone/issues/65) and [scene audio](https://github.com/izu-san/septone/issues/66).
- **Charts and rules** — [CN, HCN and backspin](https://github.com/izu-san/septone/issues/67), [mines, invisible notes and scroll](https://github.com/izu-san/septone/issues/68), [judgments and gauges](https://github.com/izu-san/septone/issues/69) and [placement, assists and retries](https://github.com/izu-san/septone/issues/70).
- **Modes** — [Autoplay](https://github.com/izu-san/septone/issues/72) and [replay](https://github.com/izu-san/septone/issues/73). The dedicated Practice mode is out of scope. M6 tests sustained play using ordinary songs and retries.

See the [development workflow](CONTRIBUTING.md) for how issues and pull requests track progress.

### Browse SP tables

Use Python 3.11+ for the offline tests and the [16-table preparation tool](docs/specs/sp-tables.md). Run from the checkout. The tool downloads metadata only. LN and both scratch feeds redirect to unauthenticated HTTP. Omit `--legacy-http` to decline those redirects and use cached copies when available.

```sh
python3 tools/tables.py --legacy-http ~/.local/share/septone/tables/sp
./build/linux/septone --skin ~/.local/share/septone/skin/Luxe_Flat/music_select.luaskin --tables ~/.local/share/septone/tables/sp/tables.tsv
```

Add `--songs /path/to/music` to the preparation command to match extracted charts. The folder is remembered for later runs. Until the first scan every row is marked missing. A failed refresh reports a nonzero exit and keeps the last valid rows for that source. Reopen the browser to see a new snapshot. Up and Down wrap, Enter opens a table or level and Backspace returns to the parent. Enter on a local song marks it selected. Closing the window saves the current position. Reopening restores the cursor without confirming again.

### Register a library

Refresh online once to import [grade courses](docs/specs/course-entry.md) from table headers. Open a table, choose **Courses**, then confirm a course to check all songs and view the effective layout and gauge. This checks entry only. Course playback and results follow in [#12](https://github.com/izu-san/septone/issues/12).

Use a private, writable output directory. It holds absolute paths, table URLs, caches and the snapshot. To scan against the cached tables without network access, run

```sh
python3 tools/tables.py ~/.local/share/septone/tables/sp --offline --songs /path/to/music
```

To add a difficulty table, supply its HTTPS header JSON URL and a unique ID. Replace the example URL with the publisher's header.

```sh
python3 tools/tables.py ~/.local/share/septone/tables/sp --table Practice https://example.org/table/header.json
```

The command remembers extra tables even on refresh failure. Repeating an ID with a different URL fails. Use another directory to start fresh. Rerun preparation after changing files. It reuses unchanged hashes and replaces the registered folder if you specify a different one. Selection checks file presence against the last scan. An edited file can have a stale digest until rescanned. Rebuild old three-column snapshots with `--offline` to enable [confirmation and restoration](docs/specs/chart-selection.md).

### Check seven-key charts

Run the [chart preparation check](docs/specs/chart-preparation.md) without a window or audio device.

```sh
./build/linux/septone --prepare tests/fixtures/seven.bms 5489 RANDOM 5489 1
```

The check supports base-36 and case-sensitive base-62 WAV, LNOBJ and playable note IDs. The first seed chooses the chart branch once. Choose `NORMAL`, `MIRROR` or `RANDOM`, then provide one or more lane seeds. Each output row lists the destination of keys 1 through 7 followed by scratch. Repeat the lane seed for the same mapping or change it to reroll. The check counts notes and holds and reports undefined WAV references. It does not look for audio files or start playback.

### Prepare bmson charts

Run the preparation command again with `--offline` to index local bmson files against cached tables. Selection checks file presence. The [bmson parser](docs/specs/bmson.md) checks the mode when preparing the chart.

```sh
./build/linux/septone --prepare tests/fixtures/seven.bmson 0 RANDOM 5489 1
```

The first seed has no effect on bmson. Version 1.0.0 beat-7k charts use the same lane mappings as BMS. The checker reports sound and BGA event counts. Use the single-song loop for playback and judgment.

### Check input and playback

Use `./build/linux/septone --audio FILE [KEYS [OFFSET_US]]` on X11 or XWayland with PipeWire. Use a trusted local seven-key BMS, BME, BML or bmson file. Missing or empty files and undefined IDs produce warnings before the window opens. Only the missing sounds are silent. Wait for the moving bar, then press the seven keys and scratch (default `zsxdcfva` in US physical positions). Each edge prints song microseconds. The optional signed offset adds to both edges. The nearest matching sound plays even several seconds away from a note. There is no scoring.

Space suspends rendering for two seconds. Continue playing and check the trace and the buffer counts printed on resume. A red background reports input, trace or audio loss. R restarts and Escape exits. See the [audio specification](docs/specs/audio.md) for limits.

For an optional live test with quiet synthetic tones, build and run

```sh
cmake --build --preset linux --target audio_device
python3 tests/audio_check.py build/linux/audio_device --device
```

This injects SDL events inside the test process and checks timing during the pause, command overflow and retry. It cannot measure keyboard or speaker latency.

### Play one song

Use X11 or XWayland with PipeWire and trusted local files. Add the skin root to the table browser command.

```sh
root=~/.local/share/septone/skin
./build/linux/septone --skin "$root/Luxe_Flat/music_select.luaskin" \
  --tables ~/.local/share/septone/tables/sp/tables.tsv --play "$root"
```

With `--play`, highlight a song for 350 ms to hear up to 15 seconds of its [preview](docs/specs/audition.md). If there is no preview file, Septone mixes the opening from the chart. Use F2 → Playback to adjust master, music, keysound and effect levels or enable per-chart normalization. The selection skin's volume knobs share these settings.

With `--play`, [scene sounds](docs/specs/scene-sounds.md) use the `Luxe_Flat/bgm` and `Luxe_Flat/sound` directories under the skin root. Set `SEPTONE_BGM` and `SEPTONE_SOUND` to choose other directories. Set `SEPTONE_SYSTEM_VOLUME` from 0 to 100 (default 50) relative to master volume. Set `SEPTONE_LOOP_RESULT=1` to repeat clear and fail sounds.

With one controller and no settings file, press any controller button in selection to start [quick setup](docs/specs/controller-ux.md). Release it, then press START, SELECT and keys 1 through 7 as prompted. Turn the platter to assign both directions, or press two separate scratch buttons. Setup saves each step and returns to selection automatically. Press the assigned START again to finish early.

With `--play`, wait for the local chart scan, then click the right or left half of Luxe_Flat's rival selector to cycle [local opponents](docs/specs/rivals.md#fixed-selection-133), RIVAL ROTATE and Off. Hold START and turn the platter to choose a pace. Choose `RIVAL <name>` for a fixed match or `RIVAL ROTATE` to start at the lowest target and advance whenever your EX exceeds the current target. Only the last active opponent counts for the saved match. Other targets let you compare on selection without starting a match. Courses, assist, autoplay and replay exclude matches.

With a fixed rival selected, F7 opens the editor and cycles fields. F8 changes the name, strength, scratch, hold or shared fallback percentage. Hold Shift to reverse. Escape hides the editor and keeps edits in memory. F9 saves all draft slots and refreshes the generation. F9 also retries pending match saves, even with comparison off. Retry before quitting.


Press F2 in selection for [player settings](docs/specs/settings.md). Use Left and Right to switch categories and Up and Down to browse. Enter rebinds a key or lowers volume by 10% (wrapping from zero to 100%). During key capture F2 aborts. Completed valid edits save automatically. Escape returns and discards only unsaved edits. F10 retries a failed save or confirms pending changes, including F5 reset of all settings (also play options) and controller Off. Resolve conflicts before leaving. Settings use `$XDG_CONFIG_HOME/septone/settings.conf` (default `~/.config/septone/settings.conf`). If loading fails, move the file aside and restart to save again.

For manual setup use F2 → F3. Check the selected device before using Tab to switch. Bind START and SELECT under System buttons. Under Play keys, select Scratch and press Enter, then turn the platter. Use Turntable for fine tuning. New profiles use Assist Easy.

In selection, scroll with scratch, open with key 1 and go back with 2 or 4. Hold START (keyboard Q) for layout (1 forward, 2 back), gauge (3) and HS-FIX (5). SELECT (W) opens assists. Hold both for BGA (1), gauge auto-shift (2), timing auto-adjust (3), duration (4/6) and display timing (5/7). In the same Luxe_Flat panel, click SUDDEN+, LIFT or the gauge floor to change it. These play options persist across launches. Decide advances automatically. Hold START or SELECT during preload to adjust the field. READY and audio start automatically. The default keyboard lanes are Z S X D C F V and scratch is A.

At results, 6 cycles gauge graphs. Hold 7 through the fade for the same layout on standard plays or 5 to draw a fresh placement seed. Assisted plays can reroll on either key. Tap and release a white key to return to selection. See [compatibility and limits](docs/specs/compatibility.md).

Development builds use a single current settings and replay format. Earlier files cannot be loaded after #130. Move an old settings.conf aside and restart to enable saving. Old replay files still occupy slots. Explicitly saving a new replay replaces the chosen slot. Input timing calibration has been removed. Display timing still moves lane visuals without changing judgments.

This preview uses the Luxe_Flat decide background, WMII_FHD play7ac lane and BGA geometry and static play and result artwork. The client draws notes, holds, judgments, gauge and score. It uses BPM and STOP aware scroll, six gauges and the selected chart’s judgment rank and TOTAL. Results show the effective values. Unsupported rules return to selection with a warning. See the [single-song specification](docs/specs/play.md).

Finished plays save automatically to `$XDG_DATA_HOME/septone/history.sqlite3` (default `~/.local/share/septone/history.sqlite3`). Results compare prior attempts by rule group. The result screen reports save failures and late input or audio loss. Rescan edited charts before playing. See [score history](docs/specs/history.md).
