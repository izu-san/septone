"""Opt-in Linux regression. Run only in a private desktop and audio sandbox."""

import errno
import os
import signal
from pathlib import Path
import resource
import subprocess
import sys
import tempfile
import time
import unittest

from profiler import cycles


def launch():
    # Run in the disposable child. Never change the invoking process.
    os.sched_setscheduler(0, os.SCHED_IDLE | os.SCHED_RESET_ON_FORK, os.sched_param(0))
    if sys.argv[2] == "deny":
        resource.setrlimit(resource.RLIMIT_NICE, (0, 0))
    os.execv(sys.argv[3], [sys.argv[3], "--audio", sys.argv[4]])


class OutputTest(unittest.TestCase):
    def run_probe(self, mode):
        with tempfile.TemporaryDirectory() as directory, tempfile.TemporaryFile("w+") as log:
            with subprocess.Popen(["pw-profiler", "-r", "pipewire-0", "-J"], stdout=log) as monitor:
                try:
                    self.observe(mode, directory)
                finally:
                    monitor.send_signal(signal.SIGINT)
                    try:
                        monitor.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        monitor.kill()
                        raise
            trace, = Path(directory).glob("latency-*")
            line = trace.read_text().splitlines()[0]
            self.assertTrue(line.startswith("# output="))
            node, before, after, error = map(int, line[9:].split(","))
            log.seek(0)
            nodes = {r["id"] for r in cycles(log)
                     if r.get("type") == "follower" and r.get("name") == "Septone"}
            self.assertEqual(nodes, {node})
            self.assertEqual(before & ~os.SCHED_RESET_ON_FORK, os.SCHED_IDLE)
            self.assertEqual(after, self.loop_policy)
            if mode == "deny":
                self.assertEqual(after, before)
                self.assertEqual(error, errno.EPERM)
            else:
                self.assertEqual(after, os.SCHED_OTHER | (before & os.SCHED_RESET_ON_FORK))
                self.assertEqual(error, 0)

    def observe(self, mode, directory):
        env = dict(os.environ, SEPTONE_LATENCY_DIR=directory)
        env.pop("SEPTONE_PROBE_SCHEDULE", None)
        args = [sys.executable, "-B", __file__, "child", mode, binary, chart]
        with subprocess.Popen(args, env=env, stdout=subprocess.DEVNULL) as client:
            try:
                tasks = Path(f"/proc/{client.pid}/task")
                deadline = time.monotonic() + 8
                while time.monotonic() < deadline and client.poll() is None:
                    try:
                        loop = next(t for t in tasks.iterdir()
                                    if (t / "comm").read_text().strip() == "septone")
                    except (FileNotFoundError, StopIteration):
                        time.sleep(0.02)
                        continue
                    time.sleep(0.5)
                    self.assertNotEqual(int(loop.name), client.pid)
                    self.assertEqual(os.sched_getscheduler(client.pid),
                                     os.SCHED_IDLE | os.SCHED_RESET_ON_FORK)
                    self.loop_policy = os.sched_getscheduler(int(loop.name))
                    self.assertEqual(client.wait(timeout=10), 0)
                    return
                self.fail("PipeWire output thread unavailable")
            finally:
                if client.poll() is None:
                    client.kill()

    def test_restore(self):
        self.run_probe("allow")

    def test_denied(self):
        self.run_probe("deny")


if __name__ == "__main__":
    if sys.argv[1:2] == ["child"]:
        launch()
    binary, chart = sys.argv[1:]
    unittest.main(argv=[sys.argv[0]])
