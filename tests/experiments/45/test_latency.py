import unittest

from latency import summarize


class LatencyTest(unittest.TestCase):
    def test_ranks(self):
        result = summarize(1, 1000, [(1, i, 0, 1000-i) for i in range(1000)])
        self.assertEqual(result["median_us"], 500.5)
        self.assertEqual(result["p95_us"], 950)
        self.assertEqual(result["p99_us"], 990)
        self.assertEqual(result["max_us"], 1000)
        self.assertEqual(result["jitter_us"], 489.5)

    def test_late_and_invalid(self):
        result = summarize(2, 5, [(2, 1, 50000, 58000), (2, 0, 0, 60000),
                                  (2, 2, 0, 3), (2, 2, 0, 4), (1, 3, 0, 4),
                                  (2, 3, 5, 4), (2, 4, 0, 9000)])
        self.assertEqual(result["median_us"], 9000)
        self.assertEqual(result["max_us"], 60000)
        self.assertEqual(result["duplicates"], 1)
        self.assertEqual(result["invalid"], 2)
        self.assertEqual(result["matched"], 3)

    def test_empty(self):
        result = summarize(1, 1000, [])
        self.assertEqual(result["missing"], 1000)
        self.assertIsNone(result["p99_us"])

    def test_electrical_limits(self):
        from latency import electrical_limits

        rows = [(1, i, 0, 14500 if i < 950 else 19500 if i < 990 else 21000) for i in range(1000)]
        result = summarize(1, 1000, rows)
        self.assertTrue(electrical_limits(result, 500, 0, 0))
        self.assertFalse(electrical_limits(result, 501, 0, 0))
        self.assertFalse(electrical_limits(result, 500, 1, 0))
        self.assertFalse(electrical_limits(result, 500, 0, 1))
        self.assertFalse(electrical_limits(summarize(1, 1000, rows[:-1]), 0, 0, 0))
        for index in (949, 989):
            changed = rows.copy()
            changed[index] = (1, index, 0, rows[index][-1] + 1)
            self.assertFalse(electrical_limits(summarize(1, 1000, changed), 500, 0, 0))

    def test_software_trace(self):
        from latency import software

        header = ("id,generation,lane,capture_us,dispatch_us,selected_song_us,"
                  "enqueue_us,accepted,consumed_us,block_presentation_us,"
                  "offset_frames,block_frames,block,complete,graph_delay_us,raw_ns,sdl_before_ns,sdl_after_ns,monotonic_ns\n")
        row = "0,1,2,100,105,400,110,1,120,200,48,256,1,1,80,100,120,20120,10000\n"
        data = software([header, row, "# skipped=1 rejected=2 voice_loss=3\n",
                         "# events=1 dropped=0\n"])
        self.assertEqual(data["counters"], {"skipped": 1, "rejected": 2, "voice_loss": 3})
        report = data["1"]
        self.assertEqual(report["max_half_width_ns"], 10000)
        self.assertEqual(report["delivery"]["observed"], 1)
        self.assertEqual(report["delivery"]["median_us"], 5)
        self.assertEqual(report["queue"]["median_us"], 10)
        self.assertEqual(report["estimated"]["median_us"], 1100)
        with self.assertRaises(ValueError):
            software([header, row])
        with self.assertRaises(ValueError):
            software([header, row, "# skipped=0 rejected=0 voice_loss=0\n", "# events=1 dropped=1\n"])

if __name__ == "__main__":
    unittest.main()
