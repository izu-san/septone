# Septone

Septone is a personal BMS client for Linux written in C++23. It focuses on 1P seven-key play, with quick song selection from difficulty tables, retries, score history, and matches against local bot rivals.

The development client opens a blank SDL3 window. Song selection and gameplay are still planned.

## Confirmed requirements

Existing beatoraja skins must work without manual edits or conversion.

Septone supports only 1P seven-key play and follows upstream beatoraja for judgments, gauges, and long notes (LN). Score history starts fresh.

Required features include difficulty tables, randomization, gauges, judgments, background animations (BGA), grade courses, score history, and personal bot rivals. The [client design](docs/client-design.md) describes the scope and deferred features.

## Development environment

The initial environment runs CachyOS x86_64 with Wayland and PipeWire on a Core i9-13900K and GeForce RTX 4090.

### Build and launch on Linux

Use Clang with a C++23 standard library, CMake 3.25 or newer, Ninja, SDL 3.2 or newer and GoogleTest. The CachyOS build was tested with Clang 23.1.7, CMake 4.5.2, Ninja 1.13.2, SDL 3.4.22 and GoogleTest 1.18.0.

On CachyOS, install the development packages with `sudo pacman -S --needed gcc clang cmake ninja sdl3 gtest`. The [Linux workflow](.github/workflows/linux.yml) lists the equivalent Ubuntu 26.04 packages.

From the root of a clean checkout, run

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
./build/linux/septone
```

CTest checks quit and close events with SDL's dummy video driver and verifies the startup error for an unavailable driver. To check native Wayland separately, run `SDL_VIDEO_DRIVER=wayland ./build/linux/septone` in a desktop session. Confirm a dark window titled Septone appears, close it with the title bar and check that `echo $?` prints `0`.

## Proposed first checks

1. Use an existing local development skin as a temporary fixture.
2. Open the skin read-only in its original location and display the song selection screen.
3. Play one song from a difficulty table. Verify result persistence, retry with the same lane layout, and restoration of the selection position.

There are no plans to benchmark clients against each other. Investigate Septone if latency, audio dropouts, or rendering stutters become noticeable during regular play.

## Design documents

- [Feature inventory and client design](docs/client-design.md)
- [C++23 rationale and runtime architecture](docs/native-architecture.md)
- [Comparison of existing BMS clients](docs/bms-client-comparison.md)

## License

Septone's source code and documentation are licensed under the [GNU General Public License, version 3 only](LICENSE) (`GPL-3.0-only`).

Third-party libraries, skins, charts, music, and videos remain subject to their respective licenses.

## Development roadmap

The first goal is a complete local practice session on Linux. A player should be able to select a chart with an unchanged beatoraja skin, play it, compare results with a bot, retry, and attempt a grade course without losing or mixing records.

| Milestone | Completion check |
|---|---|
| [M1 · Song selection](https://github.com/izu-san/septone/milestone/1) | Select a local chart from a difficulty table through an unmodified skin. |
| [M2 · Play, save and retry](https://github.com/izu-san/septone/milestone/2) | Finish a seven-key song with BGA, recover scores after restart and retry with the same or a new layout. |
| [M3 · Personal bot rivals](https://github.com/izu-san/septone/milestone/3) | Keep targets stable across retries and preserve past match outcomes after skill updates. |
| [M4 · Grade courses](https://github.com/izu-san/septone/milestone/4) | Enforce course rules and keep course results separate from regular play. |

See the [development workflow](CONTRIBUTING.md) for how issues and pull requests track progress.
