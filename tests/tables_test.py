import hashlib
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import tables


class Tables(unittest.TestCase):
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
            self.assertEqual(output.read_text(),
                             "Old\t2\t[Missing] Two\nOld\t1\tOne\nNew\t1\tOne\n")
            with patch.object(tables, "fetch", side_effect=[
                {"data_url": "d"}, [row, {}], OSError("offline")
            ]):
                self.assertFalse(tables.prepare(root, sources, None))
            self.assertEqual(output.read_text().count("[Missing]"), 3)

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

    def test_catalog(self):
        self.assertEqual(len(tables.SOURCES), 16)
        self.assertEqual(len(set(tables.SOURCES.values())), 16)


if __name__ == "__main__":
    unittest.main()
