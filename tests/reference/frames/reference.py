"""Pair real beatoraja backbuffers with native surfaces. Never render reference art."""

import base64
import json
import sys
from pathlib import Path

from compare import compare
from PIL import Image, ImageChops
from route import entries, groups, route

SIZE = (2560, 1440)


def objects(path):
    result = []
    for line in path.read_text(encoding="utf-8").splitlines():
        key, box, cells, rgba, value = line.split("\t")
        # LibGDX reports viewport coordinates. Septone emits design units.
        x, y, w, h = map(float, box.split())
        cell = list(map(int, cells.split()))
        color = list(map(int, rgba.split()))
        if not key or not cell or len(cell) % 4 or len(color) != 4:
            raise ValueError("invalid object trace")
        result.append(
            {
                "id": key,
                "box": [v * 0.75 for v in (x, y, w, h)],
                "cell": cell,
                "rgba": color,
                "value": base64.b64decode(value, validate=True).decode(),
            }
        )
    if not result:
        raise ValueError("empty object trace")
    return result


def load(root, state, source, terminal=False):
    name = state["name"]
    skin, us, size = (root / f"{name}.scene").read_text().splitlines()
    scene = {f"skin/{v}": k for k, v in entries.items()}[skin]
    target = {"leave": "select", "retry": "play", "reroll": "play", "play": "play"}.get(
        state.get("command")
    )
    if scene != source and (not terminal or scene != target):
        raise ValueError(f"unexpected scene {name}")
    if int(us) != (state["ms"] * 1000 if scene == source else 0) or size != "2560 1440":
        raise ValueError(f"unmatched capture {name}")
    pixels = (root / f"{name}.rgba").read_bytes()
    if len(pixels) != 4 * SIZE[0] * SIZE[1]:
        raise ValueError(f"incomplete framebuffer {name}")
    image = Image.frombytes("RGBA", SIZE, pixels).convert("RGB")
    # Check the top-right red uptime digits in the original selection skin.
    if name == "song-999":

        def red(y):
            return sum(
                1
                for x in range(2237, 2267)
                if image.getpixel((x, y))[0] > 150 and image.getpixel((x, y))[1] < 80
            )

        if red(30) <= red(1409):
            raise ValueError("unexpected selection orientation or clock art")
    return scene, image, objects(root / f"{name}.tsv")


def main(root, native, output, selected=None):
    if selected is None:
        selected = list(route())
    dest = output / "2560x1440"
    dest.mkdir(parents=True)
    expected = [{"scene": s, "frames": fs} for s, fs in selected]
    if json.loads((native / dest.name / "runs.json").read_text()) != expected:
        raise ValueError("stale native route")
    for i, (scene, frames) in enumerate(selected):
        run = json.loads((root / f"group-{i}.json").read_text())
        if run != {"scene": scene, "frames": frames}:
            raise ValueError("stale route")
        for f in frames:
            name = f["name"]
            observed, image, layers = load(root, f, scene, f is frames[-1])
            image.save(dest / f"{name}.bmp")
            (dest / f"{name}.json").write_text(json.dumps(layers))
            actual = json.loads((native / dest.name / f"{name}.json").read_text())
            primitives = actual
            drawn = scene
            if scene in ("decide", "result"):
                drawn, us = (native / dest.name / f"{name}.scene").read_text().splitlines()
                if int(us) != (state_ms := (f["ms"] * 1000 if observed == scene else 0)):
                    raise ValueError(f"expected scene clock {state_ms} for {name}")
            if drawn == "select":
                actual = json.loads((native / dest.name / f"{name}.objects.json").read_text())
            with Image.open(native / dest.name / f"{name}.bmp") as bmp:
                rgb = bmp.convert("RGB")
                diff = compare(image, layers, rgb, actual)
                ImageChops.difference(image, rgb).save(dest / f"{name}.diff.bmp")
            if observed != drawn:
                diff["transition"] = [observed, drawn]
            record = {"scene": scene, "state": f, "size": SIZE, "diff": diff}
            if scene == "select":
                record["primitives"] = compare(image, layers, rgb, primitives)
            (dest / f"{name}.diff.json").write_text(json.dumps(record))
        print(scene, len(frames), flush=True)


if __name__ == "__main__":
    selected = groups()
    main(*(Path(arg).resolve() for arg in sys.argv[1:]), selected=selected)
