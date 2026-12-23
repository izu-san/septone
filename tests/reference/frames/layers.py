"""Compare the shared drawing subset separately from the full route."""

import json
import shutil
import sys
from collections import Counter
from pathlib import Path

from PIL import Image, ImageChops

from compare import keyed
from route import route

SIZE = "2560x1440"


def read(path):
    return json.loads(path.read_text())


def audit(native, reference):
    """Fail on changed fields outside the documented representation differences."""
    counts = Counter()
    for scene, frames in route():
        for state in frames:
            name = state["name"]
            a = keyed(read(reference / SIZE / f"{name}.json"))
            b = keyed(read(native / SIZE / f"{name}.json"))
            record = read(reference / SIZE / f"{name}.diff.json")
            diff = record.get("primitives", record["diff"])
            if "transition" in diff or (scene == "decide" and state is frames[-1] and "command" in state):
                counts["transition"] += 1
                continue
            if diff.get("order"):
                raise ValueError(f"order changed in {name}")
            for key, fields in diff.get("changed", {}).items():
                obj, other = a[key], b[key]
                label = obj["id"]
                if scene == "select" and label == "-110" and set(fields) == {"cell"}:
                    if obj["cell"] == [0, 0, 1, 1] and other["cell"] == [0, 0, -1, -1]:
                        counts["black"] += 1
                        continue
                if scene == "select" and set(fields) == {"cell"}:
                    # The loader expands a whole texture. Slider dispatches
                    # have no source region in the Java object trace.
                    if (label == "default_stagefile2_img"
                            and obj["cell"] == [0, 0, 320, 240]
                            and other["cell"] == [0, 0, -1, -1]):
                        counts["whole"] += 1
                        continue
                    sliders = {"song_scroll_cursor": 0, "default_songlistscroll2_collision": 64}
                    if (label in sliders and obj["cell"] == [0, 0, -1, -1]
                            and other["cell"] == [0, sliders[label], 64, 64]):
                        counts["slider"] += 1
                        continue
                if (scene == "select" and set(fields) in (
                        {"box", "cell", "value"}, {"cell", "value"}, {"value"})
                        and obj["value"].removeprefix("-").isdigit() and not other["value"]
                        and (len(obj["cell"]) > 4 or label == "tn_count")):
                    digits = [v for v in b.values() if v["id"] == label]
                    slots = obj["cell"]
                    cells = [slots[i:i+4] for i in range(0, len(slots), 4)]
                    painted = [(i, c) for i, c in enumerate(cells) if c[2] >= 0]
                    if not painted or len(digits) != len(painted):
                        raise ValueError(f"digit count in {name}")
                    x, y, w, h = obj["box"]
                    # The original skin centers density and timing fields,
                    # left-aligns TOTAL and tightens BPM digit spacing.
                    centered = {"note_count", "ln_count", "scr_count", "bss_count",
                                "peak_count", "end_count", "ave_count",
                                "default_optionpanel_judgetiming"}
                    spare = len(cells) - len(digits)
                    shift = spare / 2 if label in centered else spare if label == "total_count" else 0
                    step = w - 1 if label == "bpm_max_count" else w
                    for digit, (i, cell) in zip(digits, painted, strict=True):
                        box = (x + (i - shift) * step, y, w, h)
                        if (cell != digit["cell"] or digit["rgba"] != obj["rgba"]
                                or any(abs(l - r) > .5 for l, r in zip(box, digit["box"], strict=True))):
                            raise ValueError(f"digit placement in {name}")
                    counts["number"] += 1
                    continue
                raise ValueError(f"unclassified fields in {name} at {key}")
    print(dict(counts))


def masks(native, reference, work):
    """Select by object type and ID before looking at any pixel errors."""
    counts = Counter()
    for scene, frames in route():
        for state in frames:
            name = state["name"]
            first = read(reference / SIZE / f"{name}.json")
            second = read(native / SIZE / f"{name}.json")
            diff = read(reference / SIZE / f"{name}.diff.json")["diff"]
            upstream = {
                o["id"] for o in first
                if o["cell"][2] > 0 or len(o["cell"]) > 4 or o["value"]
            }
            local = {
                o["id"] for o in second
                if o["cell"][2] > 0 or o["value"] or o["id"] == "-110"
            }
            keep = upstream & local
            if "transition" in diff or (scene == "decide" and state is frames[-1] and "command" in state):
                counts["transition"] += 1
                keep.clear()
            else:
                if scene == "decide":
                    if "bg" not in upstream or "bg" not in local:
                        raise ValueError(f"missing background in {name}")
                if scene == "result":
                    for field, alias in ((101, "now_exscore"), (177, "now_miss")):
                        digits = {k for k in local if k.startswith(f"score:{field}:")}
                        if digits and alias in upstream:
                            keep.update(digits)
                            keep.add(alias)
                if not keep:
                    raise ValueError(f"empty comparison in {name}")
                counts[scene] += 1
            with (work / f"{name}.ids").open("x") as out:
                out.writelines(key + "\n" for key in sorted(keep))
    print(dict(counts))


def instrument(work, dest):
    """Create fresh native and Java sources for the second pass only."""
    src = Path(__file__).resolve().parents[3]
    dest.mkdir()
    for name in ("src", "tests"):
        shutil.copytree(src / name, dest / name)
    for name in ("CMakeLists.txt", "CMakePresets.json"):
        shutil.copyfile(src / name, dest / name)

    def edit(file, old, new):
        data = file.read_text()
        if data.count(old) != 1:
            raise ValueError(f"stale instrumentation in {file}")
        file.write_text(data.replace(old, new))

    harness = dest / "tests/reference/frames"
    java = harness / "Frames.java"
    edit(java, "  String scene;", """  public static java.util.Set<String> keep;
  String scene;""")
    edit(java, "        us = previous;", """        keep = new java.util.HashSet<>(Files.readAllLines(Path.of("/work/" + name + ".ids")));
        us = previous;""")
    hook = "bms.player.beatoraja.Frames.drawn.add(obj);"
    skin = dest / "Skin.java"
    shutil.copyfile(work / "src/bms/player/beatoraja/skin/Skin.java", skin)
    edit(skin, hook, hook + """
        if (bms.player.beatoraja.Frames.keep != null &&
            !bms.player.beatoraja.Frames.keep.contains(bms.player.beatoraja.Frames.ids.get(obj))) return;""")

    cpp = harness / "capture.cpp"
    edit(cpp, "namespace fs =", """#include <set>
std::set<std::string> keep;
void selectLayers(const nlohmann::json &f) {
  keep.clear();
  std::ifstream ids(std::filesystem::path(REFERENCE_DIR) / (f.at("name").get<std::string>() + ".ids"));
  if (!ids) throw std::runtime_error("missing mask");
  for (std::string line; std::getline(ids, line);) keep.insert(line);
}
namespace fs =""")
    edit(cpp, "    if (!renderer.present", "    selectLayers(f);\n    if (!renderer.present")
    edit(cpp, "    s.skin.us =", "    selectLayers(f);\n    s.skin.us =")
    for file, var in (("preview_renderer", "item"), ("stage", "e")):
        path = dest / "src" / (file + ".cpp")
        path.write_text('#include <set>\n#include <string>\nextern std::set<std::string> keep;\n' + path.read_text())
        anchor = f"auto &{var} : skin.items()) {{"
        edit(path, anchor, anchor + f"\n        if (!::keep.contains({var}.id)) continue;")
    stage = dest / "src/stage.cpp"
    data = stage.read_text()
    start = data.index("      if (initial == Screen::Game) {", data.index("cairo_surface_mark_dirty"))
    end = data.index("      if (sink) {", start)
    stage.write_text(data[:start] + data[end:])
    for _, frames in route():
        for state in frames:
            filename = state["name"] + ".ids"
            shutil.copyfile(work / filename, dest / "tests/reference" / filename)


def compare(native, gl, work):
    counts = Counter()
    for scene, frames in route():
        for state in frames:
            name = state["name"]
            if not (work / f"{name}.ids").read_text():
                counts["transition"] += 1
                continue
            pixels = (gl / f"{name}.rgba").read_bytes()
            a = Image.frombytes("RGBA", (2560, 1440), pixels).convert("RGB")
            with Image.open(native / SIZE / f"{name}.bmp") as image:
                b = image.convert("RGB")
            if a.size != b.size:
                raise ValueError(name)
            r, g, b = ImageChops.difference(a, b).split()
            peak = ImageChops.lighter(r, ImageChops.lighter(g, b))
            errors = sum(peak.histogram()[3:])
            if errors:
                raise ValueError(f"{name} differs at {errors} pixels")
            counts[scene] += 1
    if counts != Counter(select=43, decide=17, play=25, result=24, transition=5):
        raise ValueError(f"incomplete shared route {counts}")
    print(dict(counts))


if __name__ == "__main__":
    command, *args = sys.argv[1:]
    {"audit": audit, "masks": masks, "instrument": instrument, "compare": compare}[command](*map(Path, args))
