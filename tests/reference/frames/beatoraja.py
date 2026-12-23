"""Offline only. Run each group in a fresh Linux namespace and private profile."""

import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from route import groups, route

here = Path(__file__).resolve().parent
# This script runs inside bubblewrap. A failed preflight must never launch X.
start = """
set -eu
ulimit -c 0
test ! -e /run
test ! -e /dev/input
test ! -e /dev/uinput
test ! -e /tmp/.X11-unix
for family in unix tcp tcp6; do
    test "$(wc -l < /proc/net/$family)" = 1
done
mkdir /tmp/.X11-unix /tmp/session
cd /tmp/session
mkdir table
for part in skin font folder random defaultsound; do ln -s /work/$part .; done
ln -s /output images
mkdir -p songs/Folder/Seven
cp /tests/taps.bms songs/Folder/Seven/
sed 's/Eight taps/Second song/' /tests/taps.bms >songs/Folder/Seven/second.bms
if [ -f /variation.bms ]; then cp /variation.bms songs/Folder/Seven/second.bms; fi
export LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe DISPLAY=:93 ALSOFT_DRIVERS=null LC_ALL=C.UTF-8
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json __GLX_VENDOR_LIBRARY_NAME=mesa
/Xvfb :93 -nolisten tcp -screen 0 2560x1440x24 -noreset &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT
sleep 0.5
kill -0 "$pid"
java -Duser.timezone=UTC -Xmx3g -Djava.awt.headless=true -Dorg.lwjgl.glfw.platform=x11 bms.player.beatoraja.Frames
"""


def capture(work, skins, jdk, xvfb, output, groups=None):
    output.mkdir(mode=0o700)

    def group(item):
        i, (scene, frames) = item
        spec = output / f"group-{i}.json"
        spec.write_text(json.dumps({"scene": scene, "frames": frames}))
        scratch = output / f"skin-{i}.log"
        scratch.touch()
        args = [
            "bwrap",
            "--unshare-all",
            "--die-with-parent",
            "--new-session",
            "--clearenv",
            "--ro-bind",
            "/usr",
            "/usr",
            "--symlink",
            "usr/lib",
            "/lib64",
            "--symlink",
            "usr/lib",
            "/lib",
            "--symlink",
            "usr/bin",
            "/bin",
            "--ro-bind",
            "/etc",
            "/etc",
            "--dev",
            "/dev",
            "--proc",
            "/proc",
            "--tmpfs",
            "/tmp",
            "--ro-bind",
            work,
            "/work",
            "--ro-bind",
            jdk,
            "/jdk",
            "--ro-bind",
            xvfb,
            "/Xvfb",
            "--ro-bind",
            here.parent,
            "/tests",
            "--bind",
            output,
            "/output",
            "--ro-bind",
            spec,
            "/work/run.json",
        ]
        if frames[0].get("variation"):
            args.extend(["--ro-bind", here / "variation.bms", "/variation.bms"])
        for pack in ("Luxe_Flat", "WMII_FHD"):
            args.extend(["--ro-bind", skins / pack, "/work/skin/" + pack])
        # The selection skin opens its log for writing during both configuration passes.
        args.extend(
            [
                "--bind",
                scratch,
                "/work/skin/Luxe_Flat/select_skinparts/load_log.txt",
                "--setenv",
                "PATH",
                "/jdk/bin:/usr/bin",
                "--setenv",
                "HOME",
                "/tmp",
                "--setenv",
                "CLASSPATH",
                "/work/out:/work/src:/work/deps/*",
                "--chdir",
                "/work",
                "/bin/sh",
                "-c",
                start,
            ]
        )
        with (output / f"group-{i}.log").open("w") as log:
            subprocess.run(
                args,
                stdin=subprocess.DEVNULL,
                stdout=log,
                stderr=log,
                timeout=150,
                check=True,
            )
        print(i, scene, len(frames), flush=True)

    with ThreadPoolExecutor(max_workers=2) as pool:
        list(pool.map(group, enumerate(route() if groups is None else groups)))


if __name__ == "__main__":
    os.umask(0o077)
    selected = groups()
    capture(*(Path(p).resolve() for p in sys.argv[1:]), groups=selected)
