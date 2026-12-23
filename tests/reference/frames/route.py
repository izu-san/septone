"""Independent runs. Times and timer starts are scene milliseconds."""

import json
import subprocess
import sys
from pathlib import Path

entries = {
    "select": "Luxe_Flat/music_select.luaskin",
    "decide": "Luxe_Flat/decide/decide.json",
    "play": "WMII_FHD/play/play7ac.luaskin",
    "result": "WMII_FHD/result/result.luaskin",
}
sizes = [(2560, 1440)]


def at(label, *times, **state):
    return [dict(name=f"{label}-{t}", ms=t, **state) for t in times]


def boundary(label, ms, **state):
    return at(label, ms - 1, ms, ms + 1, **state)


def route():
    yield (
        "select",
        (
            at("song", 0, 999)
            + at("previous", 1000, step=-1)
            + at("scroll", 1001, 1299)
            + at("next", 1300, step=1)
            + at("settle", 1301, 1600)
        ),
    )
    yield (
        "select",
        (
            at("root", 999, nav="none", folder=True)
            + at("open", 1000, nav="open", folder=True)
            + at("level", 1001, 1299, folder=True)
            + at("enter", 1300, nav="open", folder=False)
            + at("track", 1301, 1599, folder=False)
            + at("back", 1600, nav="back", folder=True)
            + at("parent", 1601, 1899, folder=True)
            + at("close", 1900, nav="back", folder=True)
            + at("closed", 1901, folder=True)
        ),
    )
    for panel in range(1, 4):
        yield (
            "select",
            (
                at(f"before{panel}", 999)
                + at(f"panel{panel}", 1000, 1001, 1299, 1300, 1301, panel=panel)
                + at(f"close{panel}", 1302)
            ),
        )
    yield (
        "decide",
        at("entry", 0)
        + boundary("input", 700)
        + at("timeout", 2999, 3000)
        + at("timeout", 3001, fade=3001),
    )
    for action in ("skip", "cancel"):
        yield (
            "decide",
            at(action, 700, press=action)
            + at(
                action,
                701,
                702,
                1200,
                1201,
                1202,
                fade=701,
                command="play" if action == "skip" else "leave",
            ),
        )
    yield (
        "play",
        (
            at("load", 0, 3499, 3500)
            + at("ready", 3501, 3502, 4700, 4701, ready=3501)
            + at(
                "play",
                4702,
                4703,
                5676,
                5677,
                5678,
                7402,
                9165,
                9702,
                ready=3501,
                play=4702,
            )
        ),
    )
    yield "play", boundary("adjust", 3500, adjust=True)
    yield "play", at("failure", 4702, 9202, 9702, ready=3501, play=4702, fail=True)
    yield "result", at("failed", 0, 500, 1000, fail=True)
    yield (
        "result",
        (
            at("complete", 0)
            + boundary("bar", 100)
            + boundary("loop", 300)
            + boundary("gate", 500)
            + at("graph", 502, graph=3, press="graph")
            + at("graph", 503, graph=3)
            + at("exit", 1000, graph=3, press="exit", fade=1000)
            + at("exit", 1999, 2000, 2001, graph=3, fade=1000, command="leave")
        ),
    )
    for action in ("retry", "reroll"):
        yield (
            "result",
            (
                at(action, 501, press=action, fade=501)
                + at(action, 1500, 1501, 1502, fade=501, command=action)
            ),
        )
    for seed in (42, 43):
        yield "play", at(f"retry{seed}", 0, 3500, seed=seed)
    yield "select", at("return", 0, 1)



def supplemental():
    yield "select", (
        at("variation", 999, variation=True)
        + at("hold", 1000, step=1)
        + at("analyze", 1350, 1351, 1500)
    )
    yield "select", (
        at("table", 999, nav="none", table=True, folder=True)
        + at("hash", 1000, nav="open", folder=True)
        + at("indexed", 1100, nav="open", folder=False)
        + at("missing", 1101, step=1)
        + at("missingidle", 1500)
        + at("wrap", 1501, step=1)
        + at("rapid", 1502, step=-1)
        + at("recover", 1503, step=-1)
        + at("cancel", 1504, nav="back", folder=True)
    )
    yield "select", (
        at("switchstart", 999, panel=1)
        + at("switchselect", 1100, 1401, panel=2)
        + at("switchboth", 1402, 1703, panel=3)
        + at("negative", 1704, panel=3, offset=-12)
        + at("positive", 1705, panel=3, offset=17)
        + at("switchclose", 1706, 2007)
    )
    yield "select", (
        at("await", 999)
        + at("published", 1000, art=True)
        + at("away", 1001, step=1)
        + at("again", 1002, step=-1)
    )
    yield "select", (
        at("resume", 0, 999, scored=True)
        + at("unplayed", 1000, step=1)
        + at("restored", 1001, step=-1)
    )


def groups():
    if "--supplemental" in sys.argv:
        sys.argv.remove("--supplemental")
        return list(supplemental())
    return list(route())


if __name__ == "__main__":
    selected = groups()
    binary, root, output = map(Path, sys.argv[1:])
    runs = [{"scene": s, "frames": f} for s, f in selected]
    for w, h in sizes:
        dest = output / f"{w}x{h}"
        dest.mkdir(parents=True)
        subprocess.run(
            [binary.resolve(), root.resolve(), str(w), str(h)],
            input=json.dumps(runs),
            text=True,
            cwd=dest,
            check=True,
        )
        (dest / "runs.json").write_text(json.dumps(runs))
