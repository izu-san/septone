"""Instrument only a disposable export of the pinned upstream source."""

from pathlib import Path

base = Path("src/bms/player/beatoraja")


def replace(file, before, after, count=1):
    path = base / (file + ".java")
    s = path.read_text()
    if s.count(before) != count:
        raise ValueError((path, before))
    path.write_text(s.replace(before, after))


replace(
    "TimerManager",
    "nowmicrotime = ((System.nanoTime() - starttime) / 1000);",
    "nowmicrotime = Frames.us;",
    2,
)
replace("MainController", "input.startPolling();", "")
replace(
    "TimerManager",
    "starttime = System.nanoTime();",
    "starttime = System.nanoTime(); Frames.us = 0;",
)
replace(
    "MainController",
    "final long time = System.currentTimeMillis();",
    "final long time = prevtime + 1;",
)
replace(
    "MainController",
    "cl.setTimeInMillis(System.currentTimeMillis());",
    "cl.setTimeInMillis(1704067200000L + Frames.us / 1000);",
)
replace(
    "MainController", "Math.min(Gdx.graphics.getDeltaTime(), 1 / 30f)", "Frames.delta"
)
replace("play/KeyInputProccessor", "judge.start();", "")
replace(
    "skin/json/JSONSkinLoader",
    "skin.add(obj);",
    "bms.player.beatoraja.Frames.ids.put(obj,dst.id); skin.add(obj);",
)
replace(
    "skin/Skin",
    "private void drawObject(SkinObject obj) {",
    "private void drawObject(SkinObject obj) { bms.player.beatoraja.Frames.drawn.add(obj);",
)
replace(
    "skin/SkinLoader",
    "imagefile = l.get((int) (Math.random() * l.size));",
    "l.sort(); imagefile = l.first();",
)
replace(
    "skin/SkinHeader",
    "int op = customOption.getDefaultOption();",
    "int op = customOption.option.length>0 ? customOption.option[0] : customOption.getDefaultOption();",
)
replace(
    "MainController",
    "return System.currentTimeMillis() - boottime;",
    "return Frames.us / 1000;",
)
replace(
    "play/SkinGauge",
    "Math.random()",
    "bms.player.beatoraja.Frames.gaugeRandom.nextDouble()",
)
for vm, lib in (("globals", "JseMathLib"), ("sandbox", "MathLib")):
    line = f"{vm}.load(new {lib}());"
    replace(
        "skin/lua/SkinLuaAccessor",
        line,
        line
        + f' {vm}.get("math").get("randomseed").call(org.luaj.vm2.LuaValue.valueOf(42));',
    )
