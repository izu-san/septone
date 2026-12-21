"""Check preflight failures or run the optional live PipeWire probe."""

import math
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import wave


def tone(path, hz):
    with wave.open(str(path), "wb") as stream:
        stream.setparams((1, 2, 44100, 0, "NONE", ""))
        stream.writeframes(b"".join(
            struct.pack("<h", int(350 * math.sin(i * hz * math.tau / 44100)))
            for i in range(4410)))


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    file = root / "smoke.bms"
    tone(root / "tone.wav", 440)
    tone(root / "key.wav", 660)
    header = "#BPM 120\n#WAV01 tone.ogg\n#WAV02 key.wav\n"
    if "--device" in sys.argv:
        file.write_text(header + "#00001:01010101\n#00059:0201\n")
        run = subprocess.run([sys.argv[1], "--audio", file], stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, timeout=10)
        print("\n".join(line for line in run.stdout.splitlines() if "lane" not in line))
        run.check_returncode()
        pause = run.stdout.split("Pausing rendering")[1]
        edges, counts = pause.split("Pause delta ")
        frames, blocks = map(int, re.findall(r"\d+", counts)[:2])
        assert frames > 80000 and blocks > 0
        assert "Attempt 1 audio command queue full" in edges
        for attempt in (1, 2):
            down, up = map(int, re.findall(
                rf"Attempt {attempt} lane 7 (?:down|up) (-?\d+) us", edges)[:2])
            print(attempt, down, up)
            assert 150000 < up - down < 250000
            assert down > 500000 if attempt == 1 else 0 < down < 500000
    else:
        (root / "bad.wav").write_bytes(b"broken")
        (root / "escape").symlink_to(Path(__file__).resolve())
        for name, channel, error in [
                ("bad.wav", "#00019:03", "unsupported"),
                ("../outside", "#00019:01\n#00001:03", "unsafe"),
                ("escape", "#00019:03", "unsafe")]:
            file.write_text(header + f"#WAV03 {name}\n{channel}\n")
            run = subprocess.run([sys.argv[1], "--audio", file], capture_output=True,
                                 text=True, timeout=5)
            assert run.returncode == 1 and f"channel 3 {name}: {error}" in run.stderr, run
        # Prevent device startup after warnings. A missing asset must not
        # terminate preflight or hide the next unresolved channel.
        env = dict(os.environ, DISPLAY="")
        file.write_text(header + "#WAV03 missing.wav\n#00059:0103\n#00001:0404\n")
        run = subprocess.run([sys.argv[1], "--audio", file], capture_output=True,
                             text=True, timeout=5, env=env)
        assert "Warning: channel 3 missing.wav: missing file" in run.stderr, run
        assert run.stderr.count("Warning: channel 4 undefined") == 1, run
        (root / "empty.wav").touch()
        with wave.open(str(root / "zero.wav"), "wb") as empty:
            empty.setparams((1, 2, 44100, 0, "NONE", ""))
        file.write_text(header + "#WAV03 empty.wav\n#WAV04 zero.wav\n#00059:0304\n")
        run = subprocess.run([sys.argv[1], "--audio", file], capture_output=True,
                             text=True, timeout=5, env=env)
        assert "Warning: channel 3 empty.wav: empty audio" in run.stderr, run
        assert "Warning: channel 4 zero.wav: empty audio" in run.stderr, run
        file.write_text(header + "#WAV03 key.wav/sub.wav\n#WAV04 key.wav/sub.wav\n"
                         "#00019:03040304\n")
        run = subprocess.run([sys.argv[1], "--audio", file], capture_output=True,
                             text=True, timeout=5, env=env)
        for channel in (3, 4):
            assert run.stderr.count(
                f"Warning: channel {channel} key.wav/sub.wav: missing file") == 1, run
        bmson = root / "missing.bmson"
        bmson.write_text("""{"version":"1.0.0","info":{"init_bpm":120},
            "sound_channels":[
              {"name":"key.wav","notes":[{"x":7,"y":0}]},
              {"name":"layer.wav","notes":[{"x":7,"y":0}]}]}""")
        run = subprocess.run([sys.argv[1], "--audio", bmson], capture_output=True,
                             text=True, timeout=5, env=env)
        assert "Warning: channel 2 layer.wav: missing file" in run.stderr, run
