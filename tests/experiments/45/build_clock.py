"""Configure a fresh Linux measurement build without changing the installed SDL."""

import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tarfile


def configure(source, output):
    if "SDL3_DYNAMIC_API" in os.environ or "LD_LIBRARY_PATH" in os.environ:
        raise SystemExit("Remove dynamic library overrides before measuring")
    root = Path(__file__).resolve().parents[3]
    output = output.resolve()
    output.mkdir(mode=0o700)
    with source.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
        if digest != "60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427":
            raise SystemExit("Expected the official SDL3-3.4.22.tar.gz release")
        stream.seek(0)
        with tarfile.open(fileobj=stream) as archive:
            archive.extractall(output, filter="data")

    tree = output / "SDL3-3.4.22"
    timer = tree / "src/timer/unix/SDL_systimer.c"
    text = timer.read_text()
    old = "#define SDL_MONOTONIC_CLOCK CLOCK_MONOTONIC_RAW"
    if text.count(old) != 1:
        raise SystemExit("Unexpected SDL timer implementation")
    timer.write_text(text.replace(old, "#define SDL_MONOTONIC_CLOCK CLOCK_MONOTONIC"))

    def cmake(*args):
        subprocess.run(["cmake", *args], check=True)

    sdl = output / "sdl"
    flags = ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"]
    cmake("-S", tree, "-B", sdl, *flags, "-DSDL_TEST_LIBRARY=OFF", "-DSDL_TESTS=OFF")
    cmake("--build", sdl, "-j", "6")
    with (sdl / "libSDL3.so").open("rb") as library:
        (output / "sdl.sha256").write_text(hashlib.file_digest(library, "sha256").hexdigest()+"\n")
    cmake("-S", root, "-B", output / "client", *flags, f"-DSDL3_DIR={sdl}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("Usage: build_clock.py SDL3-3.4.22.tar.gz NEW_DIRECTORY")
    configure(Path(sys.argv[1]), Path(sys.argv[2]))
