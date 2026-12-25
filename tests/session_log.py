"""Check the graphical startup boundary without a display."""
import signal
import time
import resource
import re
import os
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as state:
    secret = "private-name-secret"
    env = dict(os.environ, XDG_STATE_HOME=state, SDL_VIDEO_DRIVER=secret, SEPTONE_LOG="1")

    def launch():
        result = subprocess.run([sys.argv[1], "--skin", secret], capture_output=True,
                                env=env, timeout=3)
        assert result.returncode == 1 and b"SDL_Init" in result.stderr and not result.stdout

    launch()
    folder = Path(state, "septone", "logs")
    journal = folder / "session.log"
    assert journal.exists(), "missing startup diagnostics"
    lines = journal.read_text()
    assert "sdl_video_init" in lines and "exit value=1" in lines and secret not in lines
    assert journal.stat().st_mode & 0o777 == 0o600
    assert folder.stat().st_mode & 0o777 == 0o700
    launch()
    assert journal.read_text().count("sdl_video_init") == 2
    def check_secondary():
        secondary = folder / "secondary.log"
        before = secondary.read_text().count("sdl_video_init") if secondary.exists() else 0
        launch()
        assert secondary.read_text().count("sdl_video_init") == before + 1

    for prefix in ("", "# Sept"):
        journal.write_text(prefix)
        check_secondary()
        assert journal.read_text() == prefix
    journal.write_text("foreign")
    launch()
    assert journal.read_text() == "foreign"
    journal.unlink()
    journal.symlink_to("/dev/full")
    launch()
    assert journal.is_symlink()

    journal.unlink()
    env["SEPTONE_LATENCY_DIR"] = state

    def run_scenario():
        subprocess.run([sys.argv[2]], input="scenario\n", text=True, env=env, check=True,
                       timeout=5, cwd=state)

    # Resolve the executable before changing directories.
    sys.argv[2] = os.path.abspath(sys.argv[2])
    env["XDG_DATA_HOME"] = str(Path(state, "blocked"))
    Path(env["XDG_DATA_HOME"]).write_text("private-profile")
    run_scenario()
    data = journal.read_text()
    events = ["sample_missing", "late_clamped", "command_queue_full value=4",
              "voice_loss value=256", "skipped_buffer_unknown", "long_frame_unknown value=1",
              "invalid_replay_data", "write_failed_check_storage",
              "history_write_failed", "play retry", "attempt=2", "attempt=1", "exit value=0"]
    tail = data
    for event in events:
        assert event in tail, (event, data)
        tail = tail.split(event, 1)[1]
    assert "private-" not in data and "repeats=2" in data
    assert data.count("history_write_failed") == 1
    assert "repeated_write_failures value=51" in data
    assert data.count("course database_save_failed") == data.count("course saved") == 1
    assert "attempt=2 " in next(line for line in data.splitlines() if "course saved" in line)
    session = data.split("session=")[1].split()[0]
    trace, = Path(state).glob(f"latency-{session}-1-*")
    output, anchors = trace.read_text().split("\n", 1)
    assert output == "# output=4294967295,-1,-1,0"
    assert anchors.startswith("# anchor=")
    del env["SEPTONE_LATENCY_DIR"]

    with journal.open("ab") as out:
        out.write(b"x" * (1024 * 1024 - journal.stat().st_size))
    launch()
    assert (folder / "previous.log").read_text().startswith(data)
    with journal.open("ab") as out:
        out.write(b"partial")
    launch()
    assert "partial\nutc_us=" in journal.read_text()
    second = journal.read_bytes()
    with journal.open("ab") as out:
        out.write(b"x" * (1024 * 1024 - journal.stat().st_size))
    launch()
    assert (folder / "previous.log").read_bytes().startswith(second)
    assert len(list(folder.glob("*.log"))) == 3
    previous = folder / "previous.log"
    previous.write_text("foreign")
    check_secondary()
    assert previous.read_text() == "foreign"
    previous.unlink()

    def wait_for(predicate):
        for _ in range(300):
            if predicate():
                return
            time.sleep(.01)
        raise AssertionError("no writer progress")

    def start():
        proc = subprocess.Popen([sys.argv[2]], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                text=True, env=env, cwd=state)
        proc.stdin.write("checkpoint\n")
        proc.stdin.flush()
        assert proc.stdout.readline() == "ready\n"
        return proc

    def writer(proc):
        return int(Path(f"/proc/{proc.pid}/task/{proc.pid}/children").read_text().strip())

    proc = start()
    wait_for(lambda: "checkpoint" in journal.read_text())
    saved = journal.read_bytes()
    check_secondary()
    proc.kill()
    proc.wait(timeout=2)
    time.sleep(.1)
    launch()
    assert journal.read_bytes().startswith(saved)
    assert "exit value=0" not in journal.read_text()
    for action in (signal.SIGCONT, signal.SIGKILL, signal.SIGSTOP):
        proc = start()
        child = writer(proc)
        os.kill(child, signal.SIGSTOP)
        proc.stdin.write("burst\n")
        proc.stdin.flush()
        assert proc.stdout.readline().split()[1:] == ["4", "256"]
        assert proc.stdout.readline() == "ready\n"
        os.kill(child, action)
        time.sleep(.1)
        proc.communicate("checkpoint\n", timeout=2)
        assert proc.returncode == 0
        if action == signal.SIGCONT:
            assert re.search(r"dropped=[1-9]", journal.read_text())

    ancestor = Path(state, "search")
    dest = ancestor / "state"
    dest.mkdir(parents=True)
    ancestor.chmod(0o111)
    env["XDG_STATE_HOME"] = str(dest)
    try:
        launch()
        assert (dest / "septone/logs/session.log").exists()
    finally:
        ancestor.chmod(0o700)
        env["XDG_STATE_HOME"] = state

    def full():
        resource.setrlimit(resource.RLIMIT_FSIZE, (1, 1))

    subprocess.run([sys.argv[2]], env=env, input="burst\n", text=True,
                   check=True, timeout=5, preexec_fn=full)
