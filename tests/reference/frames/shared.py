"""Self-authored cross-engine probe. Keep fonts and captures outside the tree."""

import json
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image

from route import at

frames = (
    at("probe", 0)
    + at("probe", 9, 10, panel=1)
    + at("probe", 11)
    + at("probe", 20, panel=1)
)


def prepare(root, font=None):
    skin = root / "Luxe_Flat"
    (skin / "select_skinparts").mkdir(parents=True)
    (skin / "select_skinparts/load_log.txt").touch()
    (root / "WMII_FHD").mkdir()
    image = Image.new("RGBA", (12, 12), "white")
    for y in range(6, 12):
        for x in range(12):
            image.putpixel((x, y), (x * 33 % 256, 180, y * 20, (0, 128, 255)[x % 3]))
    image.save(skin / "atlas.png")
    if font:
        shutil.copyfile(font, skin / "font.ttf")
    shutil.copyfile(Path(__file__).with_suffix(".luaskin"), skin / "music_select.luaskin")


def native(binary, root, output):
    output.mkdir()
    subprocess.run(
        [Path(binary).resolve(), root.resolve(), "2560", "1440"],
        cwd=output,
        input=json.dumps([dict(scene="select", frames=frames)]),
        text=True,
        check=True,
    )


def compare_run(reference, output):
    from compare import compare
    from reference import load

    mismatches = {}
    for state in frames:
        name = state["name"]
        _, image, objects = load(reference, state, "select")
        with Image.open(output / f"{name}.bmp") as rendered:
            diff = compare(
                image,
                objects,
                rendered.convert("RGB"),
                json.loads((output / f"{name}.json").read_text()),
            )
        if diff:
            mismatches[name] = diff
    return mismatches


if __name__ == "__main__":
    command, root, *args = sys.argv[1:]
    root = Path(root).resolve()
    if command == "prepare":
        prepare(root, *args)
    elif command == "reference":
        import beatoraja

        work, jdk, xvfb, output = map(Path, args)
        beatoraja.capture(work.resolve(), root, jdk.resolve(), xvfb.resolve(),
                          output.resolve(), [("select", frames)])
    elif command == "native":
        binary, output = args
        native(binary, root, Path(output))
    elif command == "compare":
        differences = compare_run(root, Path(args[0]))
        if differences:
            raise SystemExit(json.dumps(differences))
        print(f"Matched all {len(frames)} pixel and object comparisons")
    else:
        raise SystemExit("Expected prepare, reference, native or compare")
