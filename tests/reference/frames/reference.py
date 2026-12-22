"""Local destination probe. See README for coverage limits."""

import json
import subprocess
import sys
from collections import defaultdict
from functools import lru_cache
from pathlib import Path

from compare import compare
from PIL import Image, ImageChops
from route import entries, route, sizes

here = Path(__file__).resolve().parent


def states(scene, frames):
    trace = (here.parent / "expected.txt").read_text().splitlines()[1:]
    for f in frames:
        result = scene == "result"
        us = (f["ms"] - f.get("play", 1000000)) * 1000
        ex, combo, gauge = (-1 if scene == "select" else 0), 0, 20
        for line in trace:
            _, press, _, _, count, score, level = map(int, line.split())
            if not f.get("fail") and (result or press <= us):
                ex, combo, gauge = score, count, level / 100
        yield " ".join(
            map(
                str,
                [
                    f["name"],
                    f["ms"],
                    f.get("step", 0),
                    f.get("panel", 0),
                    f.get("fade", -1),
                    f.get("ready", -1),
                    f.get("play", -1),
                    int(result and not f.get("fail")),
                    ex,
                    combo,
                    gauge,
                    f.get("graph", 2),
                    int(f.get("adjust", False)),
                    300 if f.get("adjust") else 200,
                    8 if f.get("fail") else 1,
                    f.get("nav", "none"),
                ],
            )
        )


def prepare(entry, scene, frames):
    rows = subprocess.check_output(
        [
            "lua",
            here / "destinations.lua",
            entry.parent,
            entry.name,
            here / "folders.tsv" if "nav" in frames[0] else "",
        ],
        input="\n".join(states(scene, frames)) + "\n",
        text=True,
    )
    positions = subprocess.check_output(
        ["java", "-Djava.awt.headless=true", "Prepare"], input=rows, text=True
    )
    layers = defaultdict(list)
    for row, pos in zip(rows.splitlines(), positions.splitlines(), strict=True):
        if pos == "-":
            continue
        name, key, source, value, *numbers = row.split("\t")
        geom = pos.split()
        obj = {
            "id": key,
            "box": list(map(float, geom[:4])),
            "value": value,
            "cell": list(map(float, numbers[:4])),
            "rgba": list(map(int, geom[4:])),
        }
        layers[name].append((obj, source))
    return layers


@lru_cache(maxsize=32)
def sheet(root, entry, source):
    prefix = f"skin/{entry.parent.name}/"
    pattern = source.removeprefix(prefix)
    if Path(pattern).is_absolute():
        raise ValueError("absolute image path")
    for path in sorted(entry.parent.glob(pattern)):
        if path.suffix.lower() == ".png" and path.resolve().is_relative_to(root):
            with Image.open(path) as image:
                return image.convert("RGBA")
    return None


def render(root, entry, scene, layers, size):
    canvas = Image.new("RGB", size, (24, 26, 32) if scene == "select" else "black")
    skipped = []
    collapsed = []
    for obj, source in layers:
        image = sheet(root, entry, source) if source else None
        if image is None:
            skipped.append(obj["id"])
            continue
        x, y, w, h = obj["box"]
        left, top = round(x * size[0] / 1920), round((1080 - y - h) * size[1] / 1080)
        width, height = round(w * size[0] / 1920), round(h * size[1] / 1080)
        if max(width, height) > 16384 or width * height > 64000000:
            raise ValueError("oversized destination")
        if width <= 0 or height <= 0:
            collapsed.append(obj["id"])
            continue
        sx, sy, sw, sh = obj["cell"]
        sw = image.width if sw == -1 else sw
        sh = image.height if sh == -1 else sh
        if not (0 < sw <= 8192 and 0 < sh <= 8192):
            raise ValueError("invalid source cell")
        image = image.crop((sx, sy, sx + sw, sy + sh))
        image = image.resize((width, height), Image.Resampling.BILINEAR)
        if obj["rgba"] != [255] * 4:
            tint = Image.new("RGBA", image.size, tuple(obj["rgba"]))
            image = ImageChops.multiply(image, tint)
        canvas.paste(image, (left, top), image)
    return canvas, skipped, collapsed


def main(root, native, output):
    output.mkdir()
    for scene, frames in route():
        entry = root / entries[scene]
        layers = prepare(entry, scene, frames)
        for size in sizes:
            key = f"{size[0]}x{size[1]}"
            dest = output / key
            dest.mkdir(exist_ok=True)
            for f in frames:
                name = f["name"]
                objects = [obj for obj, _ in layers[name]]
                if not objects:
                    raise ValueError(f"empty reference at {name}")
                image, skipped, collapsed = render(
                    root, entry, scene, layers[name], size
                )
                image.save(dest / f"{name}.bmp")
                (dest / f"{name}.json").write_text(json.dumps(objects))
                actual = json.loads((native / key / f"{name}.json").read_text())
                with Image.open(native / key / f"{name}.bmp") as bmp:
                    diff = compare(image, objects, bmp.convert("RGB"), actual)
                record = {
                    "scene": scene,
                    "state": f,
                    "size": size,
                    "diff": diff,
                    "unrasterized": skipped,
                    "collapsed": collapsed,
                }
                (dest / f"{name}.diff.json").write_text(json.dumps(record))
        print(scene, len(frames), flush=True)


if __name__ == "__main__":
    main(*(Path(arg).resolve() for arg in sys.argv[1:]))
