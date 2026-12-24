import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import tables


class Tables(unittest.TestCase):
    def test_recover_builtin_and_legacy_aliases(self):
        url = "https://example.org/header"
        with tempfile.TemporaryDirectory() as directory, patch.dict(
                tables.SOURCES, {"Base": url}, clear=True):
            root = Path(directory)
            digest = hashlib.sha256(b"one").hexdigest()
            record = dict(rows=[dict(level="A", title="Song", sha256=digest)],
                          course=[dict(name="Course", sha256=[digest], constraint=[])])
            with patch.object(tables, "refresh", return_value=record):
                tables.register(root, None, [("A", url), ("B", url)])
            (root / "Base.json").write_bytes(b"corrupt")
            chart = root / "test.bms"
            chart.write_bytes(b"one")
            with patch.object(tables, "refresh", side_effect=OSError):
                self.assertFalse(tables.apply(root, [str(root)], [["B", url], ["A", url]], False))
            rows = (root / "tables.tsv").read_text().splitlines()
            self.assertEqual([r.split("\t")[0] for r in rows],
                             ["Base", "Base", "B", "B", "A", "A", "Local songs"])
            self.assertTrue(all(bytes(chart).hex() in row for row in rows))
            self.assertTrue(rows[0].endswith("\ttable:" + bytes(chart).hex()))
            self.assertTrue(rows[-1].endswith("\t" + bytes(chart).hex()))
            self.assertFalse(tables.apply(root, [], [["A", url]], True))
            self.assertNotIn(bytes(chart).hex(), (root / "tables.tsv").read_text())

    def test_retry_reuses_completed_scan(self):
        with tempfile.TemporaryDirectory() as directory, patch.dict(tables.SOURCES, {}, clear=True):
            root = Path(directory)
            (root / "song.bms").write_bytes(b"song")
            urls = ["https://example.org/header"]
            with patch.object(tables, "load_table", side_effect=KeyboardInterrupt), self.assertRaises(
                    KeyboardInterrupt):
                tables.apply(root, [str(root)], urls, False)
            with patch.object(tables, "hash_chart", side_effect=AssertionError):
                self.assertFalse(tables.apply(root, [str(root)], urls, True))

    def test_first_refresh_interruption(self):
        with tempfile.TemporaryDirectory() as directory, patch.dict(tables.SOURCES, {}, clear=True):
            root = Path(directory)
            url = "https://example.org/header"
            data = [dict(level="1", title="Song", md5="0"*32)]
            publish = tables.publish

            def interrupted(path, *args, **kwargs):
                if path.name == "library.json" and b"local" in args[0]:
                    raise OSError("interrupted")
                publish(path, *args, **kwargs)

            with patch.object(tables, "publish", interrupted), patch.object(
                    tables, "refresh", return_value=dict(rows=data, course=[])), self.assertRaises(OSError):
                tables.apply(root, [], [url], False)
            self.assertTrue(tables.apply(root, [], [url], True))

    def test_client_failure_recovery(self):
        with tempfile.TemporaryDirectory() as directory, patch.dict(tables.SOURCES, {}, clear=True):
            root = Path(directory)
            snapshot = root / "tables.tsv"
            config = root / "library.json"
            url = "https://example.org/a"
            urls = [url]
            entries = [dict(level="1", title="Chart", md5="0"*32)]
            snapshot.write_bytes(b"unrelated")
            with self.assertRaises(ValueError):
                tables.apply(root, [], urls, True)
            self.assertEqual(snapshot.read_bytes(), b"unrelated")
            snapshot.unlink()
            with tables.writer(root), self.assertRaises(BlockingIOError):
                tables.register(root, None, [])
            with patch.object(tables, "refresh", return_value=dict(rows=entries, course=[])):
                tables.apply(root, [], urls, False)
            original = (snapshot.read_bytes(), config.read_bytes())
            with self.assertRaises(ValueError):
                tables.apply(root, [], [], True, "stale")
            with self.assertRaises(ValueError):
                tables.apply(root, [], ["http://example.org/a"], False)
            (root / ("custom." + tables.source_id(url) + ".json")).unlink()
            with patch.object(tables, "refresh", side_effect=ValueError), self.assertRaises(ValueError):
                tables.apply(root, [], urls, False)
            self.assertEqual(original, (snapshot.read_bytes(), config.read_bytes()))
            tables.apply(root, [], [], True)
            self.assertIn("Empty", snapshot.read_text())
            self.assertEqual(len(snapshot.read_text().split("\t")), 5)
            tables.apply(root, [], [], True)

    def test_client_library(self):
        with tempfile.TemporaryDirectory() as directory, patch.dict(tables.SOURCES, {}, clear=True):
            root = Path(directory)
            a, b = root / "a", root / "b"
            a.mkdir()
            b.mkdir()
            (a / "first.bms").write_bytes(b"one")
            (b / "copy.bme").write_bytes(b"one")
            (b / "extra.bmson").write_bytes(b"two")
            config = root / "library.json"
            config.write_text(json.dumps(dict(songs=str(a), tables={})))
            snapshot = root / "tables.tsv"
            urls = ["https://example.org/a", "https://example.org/b"]
            digest = hashlib.md5(b"one").hexdigest()
            entries = [dict(level="1", title="Chart", md5=digest)]
            with patch.object(tables, "refresh", return_value=dict(rows=entries, course=[])):
                tables.apply(root, [str(b), str(a)], urls, False)
            initial = snapshot.read_text()
            self.assertEqual(initial.count("Local songs\t"), 2)
            self.assertIn("first.bms", initial)
            self.assertNotIn("copy.bme", initial)
            ids = list(json.loads(config.read_text())["tables"])
            with patch.object(tables, "hash_chart", side_effect=AssertionError):
                tables.apply(root, [str(b)], urls[::-1], True)
            self.assertTrue(snapshot.read_text().startswith(ids[1] + "\t"))
            self.assertIn("copy.bme", snapshot.read_text())
            self.assertEqual((a / "first.bms").read_bytes(), b"one")
            saved = snapshot.read_bytes(), config.read_bytes()
            with self.assertRaises(OSError):
                tables.apply(root, [str(root / "lost")], [], True)
            self.assertEqual(saved, (snapshot.read_bytes(), config.read_bytes()))
            with patch.object(tables, "refresh", side_effect=OSError("offline")):
                self.assertFalse(tables.apply(root, [], urls[:1], False))
            self.assertIn("\t-\n", snapshot.read_text())
            self.assertNotIn(ids[1], snapshot.read_text())
            tables.apply(root, [], [], True)
            self.assertIn("Empty", snapshot.read_text())
            self.assertEqual(len(snapshot.read_text().split("\t")), 5)

    def test_current_cache(self):
        with tempfile.TemporaryDirectory() as directory:
            cache = Path(directory) / "table.json"
            rows = [dict(level="1", title="A", md5="a" * 32)]
            for data in (rows, {"rows": rows}, {"rows": rows, "course": []}):
                cache.write_text(json.dumps(data))
                _, success = tables.load_table("", cache, False, True)
                self.assertEqual(success, "course" in data)

    def test_course_snapshot(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "one.bms"
            path.write_bytes(b"song")
            digest = hashlib.md5(path.read_bytes()).hexdigest()
            row = dict(level=1, title="One", md5=digest)
            grade = dict(name="Grade", constraint=["grade_mirror", "gauge_lr2"],
                         md5=[digest, digest, "f"*32])
            other = dict(name="Other", sha256=["a"*64])
            url = {"A": "https://example.org/header"}
            with patch.object(tables, "fetch", side_effect=[
                    dict(data_url="data", course=[[grade], [other]]), [row]]):
                self.assertTrue(tables.prepare(root, url, root))
            snapshot = (root / "tables.tsv").read_text()
            lines = snapshot.splitlines()
            self.assertEqual(len(lines), 3)
            self.assertEqual(lines[1].split("\t")[1:3], ["Courses", "Grade"])
            payload = json.loads(lines[1].split("course:")[1])
            self.assertNotIn("version", payload)
            identity = hashlib.sha256(json.dumps(grade, sort_keys=True).encode()).hexdigest()
            self.assertEqual(lines[1].split("\t")[3], identity)
            with self.assertRaises(ValueError):
                tables.recover([lines[1].replace("course:{", 'course:{"version":1,')])
            self.assertEqual(payload["songs"], [[digest, bytes(path).hex()]]*2 +
                             [["f"*32, "-"]])
            self.assertEqual(payload["constraint"], grade["constraint"])
            self.assertTrue(tables.prepare(root, url, root, offline=True))
            self.assertEqual(snapshot, (root / "tables.tsv").read_text())
            self.assertEqual(tables.courses([grade]), [grade])
            for empty in [None, []]:
                self.assertEqual(tables.courses([dict(grade, sha256=empty)]), [grade])
            with self.assertRaises(ValueError):
                tables.courses([dict(grade, sha256=["bad"])])
            padded = dict(grade, constraint=grade["constraint"] + [""])
            self.assertEqual(tables.courses([padded]), [grade])
            for bad in [[], ["bad"], [digest, None]]:
                with self.assertRaises(ValueError):
                    tables.courses([dict(grade, md5=bad)])

    def test_refresh_and_scan(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "chart.BME").write_bytes(b"example")
            row = dict(level=1, title="One", md5=hashlib.md5(b"example").hexdigest())
            other = dict(level="2", title="Two", sha256="a" * 64)
            url = "https://example.org/h.json"
            sources = {"Old": url, "New": url}
            with patch.object(tables, "fetch", side_effect=[
                {"data_url": "data.json", "level_order": ["2", "1"]},
                [row, other], {"data_url": "d"}, [row]
            ]) as fetch:
                tables.prepare(root, sources, root)
                self.assertEqual(fetch.call_args_list[1].args[0], "https://example.org/data.json")
            output = root / "tables.tsv"
            rows = [line.split("\t") for line in output.read_text().splitlines()]
            self.assertEqual(rows[0], ["Old", "2", "Two", "a" * 64, "-"])
            path = "table:" + bytes(root / "chart.BME").hex()
            self.assertEqual(rows[1:], [[name, "1", "One", row["md5"], path]
                                        for name in ("Old", "New")])
            with patch.object(tables, "fetch", side_effect=[
                {"data_url": "d"}, [row, {}], OSError("offline")
            ]):
                self.assertFalse(tables.prepare(root, sources, None))
            self.assertEqual(output.read_text().count("\t-\n"), 3)

    def test_legacy_sources(self):
        row = dict(level="0", title="A\nB", md5="A" * 64)
        with self.assertRaises(ValueError):
            tables.normalize([row], [])
        self.assertEqual(tables.normalize([row], [], stream=True),
                         [dict(level="0", title="A B", sha256="a" * 64)])
        url = tables.SOURCES["LN"]
        with self.assertRaises(ValueError):
            tables.Publisher(url).check(url.replace("https:", "http:"))
        legacy = tables.Publisher(url, True)
        legacy.check(url.replace("https:", "http:"))
        for bad in ["http://example.org", "file:///etc/hosts", "http://script.google.com"]:
            with self.assertRaises(ValueError):
                legacy.check(bad)

    def test_corrupt_cache_and_sha256(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "Bad.json").write_text("{}")
            (root / "chart.bml").write_bytes(b"song")
            (root / "loop").symlink_to(root)
            row = dict(title="Found", level=0, sha256=hashlib.sha256(b"song").hexdigest())
            with patch.object(tables, "refresh", side_effect=[OSError("offline"), dict(rows=[row], course=[])]):
                self.assertFalse(tables.prepare(root, {"Bad": "", "Good": ""}, root))
            self.assertEqual((root / "tables.tsv").read_text(), f"Good\t0\tFound\t{row['sha256']}\ttable:{bytes(root / 'chart.bml').hex()}\n")
            with self.assertRaises(OSError):
                tables.prepare(root, {}, root / "missing")

    def test_registered_library(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            songs = root / "songs"
            songs.mkdir()
            output = root / "library"
            chart = songs / "example.BMS"
            chart.write_bytes(b"first")
            url = "https://example.org/header.json"
            row = dict(title="First", level="1", md5=hashlib.md5(b"first").hexdigest())
            with patch.dict(tables.SOURCES, {}, clear=True):
                with patch.object(tables, "refresh", return_value=dict(rows=[row], course=[])):
                    self.assertTrue(tables.register(output, songs, [("Local", url)]))
                snapshot = output / "tables.tsv"
                original = snapshot.read_bytes()
                self.assertIn(bytes(chart).hex().encode(), original)
                with patch.object(tables, "hash_chart", side_effect=AssertionError):
                    self.assertTrue(tables.register(output, None, [("Local", url)], offline=True))
                with self.assertRaises(ValueError):
                    tables.register(output, None, [("Local", url + "2")])
                with self.assertRaises(ValueError):
                    tables.register(output, None, [("../test", url)])
                with self.assertRaises(OSError):
                    tables.register(output, root / "bad", [])
                self.assertEqual(snapshot.read_bytes(), original)
                old = chart.stat()
                chart.chmod(0o600)
                if old.st_ctime_ns != chart.stat().st_ctime_ns:
                    with patch.object(tables, "hash_chart", wraps=tables.hash_chart) as hashed:
                        self.assertTrue(tables.register(output, None, [], offline=True))
                        hashed.assert_called_once()
                chart.write_bytes(b"second")
                self.assertTrue(tables.register(output, None, [], offline=True))
                self.assertTrue(snapshot.read_bytes().endswith(b"\t-\n"))
                alternate = root / "other"
                alternate.mkdir()
                (alternate / "b.bme").write_bytes(b"first")
                (alternate / "a.bme").write_bytes(b"first")
                self.assertTrue(tables.register(output, alternate, [], offline=True))
                self.assertIn(bytes(alternate / "a.bme").hex().encode(), snapshot.read_bytes())
                chart.unlink()
                self.assertTrue(tables.register(output, None, [], offline=True))

    def test_registration_on_failure(self):
        url = "https://Example.org:8443/table.json"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            with patch.dict(tables.SOURCES, {}, clear=True), patch.object(
                    tables, "refresh", side_effect=OSError("offline")) as fetch:
                self.assertFalse(tables.register(root, None, [("New", url)]))
                fetch.reset_mock()
                self.assertFalse(tables.register(root, None, []))
                fetch.assert_called_once_with(url, False)
                self.assertEqual(tables.Publisher(url).check(url), url)

    def test_bmson_bytes(self):
        data = (Path(__file__).parent / "fixtures/seven.bmson").read_bytes()
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            chart = root / "chart.BmSoN"
            chart.write_bytes(data)
            hashes = {}
            tables.scan(root, {}, {}, hashes)
            self.assertEqual(hashes[hashlib.sha256(data).hexdigest()], bytes(chart).hex())
            self.assertEqual(hashes[hashlib.md5(data).hexdigest()], bytes(chart).hex())

    def test_catalog(self):
        self.assertEqual(len(tables.SOURCES), 16)
        self.assertEqual(len(set(tables.SOURCES.values())), 16)


if __name__ == "__main__":
    unittest.main()
