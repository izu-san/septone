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
        footer = "# skipped=3 rejected=2 voice_loss=3 start_us=100 warmup_skips=2\n"
        extended = footer.rstrip() + " late_audition=1 late_endpoint=2 late_bgm=3 deferred_input=4 deferred_bgm=5\n"
        counts = software([header, row, extended, "# events=1 dropped=0\n"])["counters"]
        self.assertEqual(counts["deferred_bgm"], 5)
        measured = software([header, row, footer, "# events=1 dropped=0\n"])
        self.assertEqual(measured["counters"]["measured_skips"], 1)
        self.assertEqual(measured["measured"]["1"]["delivery"]["observed"], 1)
        warm = software([header, row, footer.replace("100 ", "101 "), "# events=1 dropped=0\n"])
        self.assertEqual(warm["measured"], {})
        with self.assertRaises(ValueError):
            software([header, row, footer.replace("skips=2", "skips=4"), "# events=1 dropped=0\n"])
        formatted = software(["# format=1,1,48000,128,48000\n",
                              "# format=3,1,44100,256,48000\n", header, row,
                              footer, "# events=1 dropped=0\n"])
        self.assertEqual(formatted["audio"]["history"][0]["stream_frames"], 128)
        self.assertTrue(formatted["audio"]["changed"])
        stalled = software(["# stall=100,201\n", header, row, footer,
                            "# events=1 dropped=0\n"])
        self.assertEqual(stalled["stall"]["1"]["estimated"]["max_us"], 1100)
        self.assertFalse(stalled["valid"])
        from workload import schedule
        ledger = schedule("idle")
        anchors = [f"# anchor={i},{i},{i}\n" for i in range(0, 510000000001, 1000000000)]
        samples = []
        for i, attack in enumerate(ledger):
            t = attack["at_us"] + 100
            samples.append(f"{i},1,0,{t},{t+5},0,{t+10},1,{t+15},{t+20},0,256,{i+1},1,"
                           f"5,{t*1000},{t*1000},{t*1000},{t*1000}\n")
        lines = anchors + ["# format=1,1,48000,256,48000\n", header] + samples + [
            "# skipped=1 rejected=0 voice_loss=0 start_us=100 warmup_skips=1\n",
            "# events=1000 dropped=0\n"]
        self.assertTrue(software(lines, ledger)["valid"])
        traced = ["# output=8,5,0,0\n"] + lines
        self.assertFalse(software(traced, ledger)["software_checks_passed"])
        profile = []
        for t in range(0, 501000000, 25000):
            profile.append(f'{{"type":"clock","nsec":{t*1000}}},')
            profile.append('{"type":"follower","id":8,"name":"Septone","xrun_count":0},')
        profile[0] = "[" + profile[0]
        profile.append('{}]')
        self.assertTrue(software(traced, ledger, profile=profile, pilot_gaps=0)["software_checks_passed"])
        profile[-2] = profile[-2].replace('count":0', 'count":1')
        self.assertIn("follower_xruns", software(traced, ledger, profile=profile)["issues"])
        lines[-2] = lines[-2].replace("warmup_skips=1", "warmup_skips=0")
        self.assertFalse(software(lines, ledger)["valid"])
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

    def test_schedule_match(self):
        from latency import compare_schedule
        from workload import schedule

        ledger = schedule("chords")
        rows = [dict(lane=lane, capture_us=100 + a["at_us"], generation=1,
                     block=1, complete=1, offset_frames=0, block_frames=256)
                for a in ledger for lane in a["lanes"]]
        self.assertEqual(compare_schedule(rows, ledger)["matched_attacks"], 1000)
        rows[6]["capture_us"] += 101
        rows[6]["block"] = 2
        self.assertEqual(compare_schedule(rows, ledger)["wide_chords"], 1)
        self.assertEqual(compare_schedule(rows, ledger)["max_frame_spread"], 256)
        rows[6]["block"] = 3
        self.assertEqual(compare_schedule(rows, ledger)["split_chords"], 1)
        rows[0]["lane"] = 3
        with self.assertRaises(ValueError):
            compare_schedule(rows, ledger)
        with self.assertRaises(ValueError):
            compare_schedule(rows[1:], ledger)

    def test_clock_alignment(self):
        from latency import align

        anchors = [(0, 20, 1010), (1000000, 1000020, 1001110)]
        rows = [{"raw_ns": 500010}]
        report = align(rows, anchors)
        self.assertEqual(rows[0]["aligned_ns"], 501060)
        self.assertEqual(report["max_half_width_ns"], 10)
        self.assertEqual(report["offset_range_ns"], 100)
        for bad in (anchors[:1], anchors[::-1], [(0, 0, 1), (2000000000, 2000000000, 2)],
                    [(0, 0, 1), (1000000, 1000000, 3000000)]):
            with self.assertRaises(ValueError):
                align(rows, bad)

    def test_slow_drift_remains_unqualified(self):
        from latency import align

        anchors = [(i * 500000000, i * 500000000, i * 500020000)
                   for i in range(40)]
        with self.assertRaises(ValueError):
            align([], anchors)
        report = align([], anchors, diagnostic=True)
        self.assertFalse(report["within_budget"])
        self.assertEqual(report["offset_range_ns"], 780000)
        self.assertEqual(report["max_step_ns"], 20000)
        self.assertEqual(report["max_residual_ns"], 0)
        with self.assertRaises(ValueError):
            align([], [(0, 0, 1), (1000000, 1000000, 3000000)], diagnostic=True)

    def test_workloads(self):
        from workload import schedule

        for name, period, lanes in (("idle", 500000, [0]), ("chords", 125000, list(range(7))),
                                    ("scratch", 50000, [7])):
            rows = schedule(name)
            self.assertEqual(rows, schedule(name))
            self.assertEqual(len(rows), 1000)
            for i, row in enumerate(rows):
                self.assertEqual(row["lanes"], lanes)
                self.assertLessEqual(abs(row["interval_us"] - period), 4000)
                if i:
                    self.assertEqual(row["at_us"], rows[i-1]["at_us"] + rows[i-1]["interval_us"])


if __name__ == "__main__":
    unittest.main()
