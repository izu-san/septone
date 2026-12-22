"""Pair real beatoraja backbuffers with native surfaces. Never render reference art."""

import base64
import json
import sys
from pathlib import Path

from compare import compare
from PIL import Image, ImageChops
from route import entries, route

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


def load(root, state):
    name = state["name"]
    skin, us, size = (root / f"{name}.scene").read_text().splitlines()
    scene = {f"skin/{v}": k for k, v in entries.items()}[skin]
    if int(us) != state["ms"] * 1000 or size != "2560 1440":
        raise ValueError(f"unmatched capture {name}")
    pixels = (root / f"{name}.rgba").read_bytes()
    if len(pixels) != 4 * SIZE[0] * SIZE[1]:
        raise ValueError(f"incomplete framebuffer {name}")
    image = Image.frombytes("RGBA", SIZE, pixels).convert("RGB")
    return scene, image, objects(root / f"{name}.tsv")


def main(root, native, output):
    dest = output / "2560x1440"
    dest.mkdir(parents=True)
    expected = [{"scene": s, "frames": fs} for s, fs in route()]
    if json.loads((native / dest.name / "runs.json").read_text()) != expected:
        raise ValueError("stale native route")
    for i, (scene, frames) in enumerate(route()):
        run = json.loads((root / f"group-{i}.json").read_text())
        if run != {"scene": scene, "frames": frames}:
            raise ValueError("stale route")
        for f in frames:
            name = f["name"]
            observed, image, layers = load(root, f)
            image.save(dest / f"{name}.bmp")
            (dest / f"{name}.json").write_text(json.dumps(layers))
            actual = json.loads((native / dest.name / f"{name}.json").read_text())
            with Image.open(native / dest.name / f"{name}.bmp") as bmp:
                rgb = bmp.convert("RGB")
                diff = compare(image, layers, rgb, actual)
                ImageChops.difference(image, rgb).save(dest / f"{name}.diff.bmp")
            if observed != scene:
                diff["transition"] = [observed, scene]
            record = {"scene": scene, "state": f, "size": SIZE, "diff": diff}
            (dest / f"{name}.diff.json").write_text(json.dumps(record))
        print(scene, len(frames), flush=True)


if __name__ == "__main__":
    main(*(Path(arg).resolve() for arg in sys.argv[1:]))
