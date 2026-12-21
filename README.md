# Septone

Septone is a personal BMS client for Linux written in C++23. It focuses on 1P seven-key play, with quick song selection from difficulty tables, retries, score history, and matches against local bot rivals.

The project is in the design phase. There is no playable implementation or release yet.

## Confirmed requirements

Existing beatoraja skins must work without manual edits or conversion.

Septone supports only 1P seven-key play and follows upstream beatoraja for judgments, gauges, and long notes (LN). Score history starts fresh.

Required features include difficulty tables, randomization, gauges, judgments, background animations (BGA), grade courses, score history, and personal bot rivals. The [client design](docs/client-design.md) describes the scope and deferred features.

## Development environment

The initial environment runs CachyOS x86_64 with Wayland and PipeWire on a Core i9-13900K and GeForce RTX 4090.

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
