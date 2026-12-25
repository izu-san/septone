import unittest
from profiler import observations, software_checks


class ProfilerTest(unittest.TestCase):
    def test_coverage(self):
        cycles = []
        for i in range(1, 9):
            cycles.extend([dict(type="clock", nsec=i*20000000),
                           dict(type="follower", id=5, name="Septone", signal=0, xrun_count=0)])

        def read(rows):
            return observations(rows, 5, 0, 40000, 60000, 200000)

        clean = read(cycles)
        self.assertTrue(clean["covered"])
        self.assertFalse(read(cycles[:-2])["covered"])
        self.assertFalse(read(cycles[4:])["covered"])
        self.assertFalse(read(cycles[:4]+cycles[6:])["covered"])
        cycles[5]["name"] = "Other"
        self.assertFalse(read(cycles)["covered"])
        cycles[5]["name"] = "Septone"
        cycles[-1]["xrun_count"] = 3
        self.assertEqual(read(cycles)["delta"], 3)
        cycles[3]["xrun_count"] = 4
        self.assertFalse(read(cycles)["covered"])
        self.assertEqual(read(cycles)["peak"], 4)

    def test_independent_gates(self):
        trace = dict(valid=True, output=dict(before=5, after=0, error=0),
                     profiler=dict(covered=True, peak=0))
        self.assertTrue(software_checks(trace, 0))
        self.assertFalse(software_checks(trace, 1))
        self.assertFalse(software_checks(trace, None))
        self.assertFalse(software_checks(dict(trace, output=dict(before=5, after=5, error=1)), 0))
        self.assertFalse(software_checks(dict(trace, profiler=dict(covered=True, peak=1)), 0))

    def test_truncated_and_wrong_stream(self):
        from profiler import cycles

        with self.assertRaises(ValueError):
            list(cycles(['[{"type":"clock","nsec":2},\n']))
        rows = cycles(['[{"type":"clock","nsec":1000000},\n',
                       '{"type":"follower","id":9,"name":"Septone","xrun_count":2},\n',
                       '{}]\n'])
        self.assertIsNone(observations(rows, 5, 0, 100, 200, 200000)["peak"])

    def test_clock_build_rejects_untrusted_input(self):
        from build_clock import configure
        from pathlib import Path
        from tempfile import TemporaryDirectory
        from unittest.mock import patch

        with TemporaryDirectory() as name, patch.dict("os.environ", {}, clear=True):
            path = Path(name)
            source = path / "sdl.tar.gz"
            source.write_bytes(b"wrong")
            with self.assertRaisesRegex(SystemExit, "official"):
                configure(source, path / "out")
            with self.assertRaises(FileExistsError):
                configure(source, path / "out")
