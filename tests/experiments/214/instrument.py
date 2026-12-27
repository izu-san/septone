"""Instrument a disposable source archive before building the opt-in X11 test."""

from pathlib import Path


def edit(name, changes):
    path = Path(name)
    text = path.read_text()
    for before, after in changes:
        if text.count(before) != 1:
            raise SystemExit(f"Unexpected source in {name}: {before}")
        text = text.replace(before, after)
    path.write_text(text)


if Path(".git").exists():
    raise SystemExit("Run only in an unpacked disposable source archive")

baseline = "class FramePacer" not in Path("src/frame.hpp").read_text()
scenario = Path(__file__).with_name("cadence.inc").read_text()
with Path("tests/x11_test.cpp").open("a") as target:
    if baseline:
        target.write("\n#define BASELINE\n")
    target.write("\n" + scenario)

swap = "return SDL_RenderPresent(r);" if baseline else "gpu->present();\n        return true;\n    }\n    if (!frame)"
edit("src/preview_renderer.cpp", [
    ("namespace {", "thread_local Uint64 submitted;\nnamespace {"),
    (swap, "submitted = SDL_GetTicksNS(); " + swap),
])

sample = "auto s = snapshot(stage);" if baseline else "auto [s, pump] = snapshot(stage);"
present = "output.present(pixels, area, skin);"
pace = "pace(epoch, started, milliHz);"
edit("src/stage.cpp", [
    ("namespace play {", """#include <cinttypes>
namespace play {
thread_local Uint64 first, submit, returned;
thread_local int64_t lane;"""),
    (sample, "first = SDL_GetTicksNS(); " + sample),
    (present, "lane = projection.display; submit = SDL_GetTicksNS(); " + present
     + " returned = SDL_GetTicksNS();"),
    (pace, pace + r"""
    std::printf("T%d %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64
                " %" PRId64 " %" PRId64 " %d %d\n", int(initial), first, submit,
                returned, SDL_GetTicksNS(), s.now, lane, int(s.hidden), int(output.gpu != nullptr));"""),
])
