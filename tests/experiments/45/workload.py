"""Generate a private, deterministic software probe fixture."""

import argparse
import json
import random
import wave
from pathlib import Path

CASES = {"idle": (500000, [0]), "chords": (125000, list(range(7))),
         "scratch": (50000, [7])}


def schedule(name):
    period, lanes = CASES[name]
    rng = random.Random(45)
    rows = []
    at = 0
    for i in range(1000):
        interval = period + rng.randint(-4000, 4000)
        rows.append(dict(attack=i, at_us=at, interval_us=interval, lanes=lanes))
        at += interval
    return rows


def fixture(name, directory):
    rows = schedule(name)
    directory.mkdir(mode=0o700)
    (directory / "ledger.json").write_text(json.dumps(rows))
    with (directory / "input.txt").open("w") as stream:
        for row in rows:
            print(row["interval_us"], sum(1 << lane for lane in row["lanes"]), file=stream)
    chart = ["#PLAYER 1", "#BPM 120", "#WAV01 key.wav"]
    chart.extend(f"#000{channel}:01" for channel in (11, 12, 13, 14, 15, 18, 19, 16))
    if name != "idle":
        chart.append("#WAV02 backing.wav")
        chart.extend(f"#{bar:03}01:02" for bar in range(75))
    (directory / "probe.bms").write_text("\n".join(chart) + "\n")
    for filename, frames in (("key.wav", 240), ("backing.wav", 96000)):
        with wave.open(str(directory / filename), "wb") as out:
            out.setparams((1, 2, 48000, 0, "NONE", ""))
            out.writeframes((b"\x00\x04" * 24 + b"\x00\xfc" * 24) * (frames // 48))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("name", choices=CASES)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    fixture(args.name, args.directory)
