"""Summarize one stage of an already aligned latency trace in microseconds."""

from statistics import median


def summarize(generation, expected, rows):
    """Rows contain generation, zero-based attack ID, start and end in us."""
    if type(expected) is not int or expected < 0 or type(generation) is not int:
        raise ValueError("Invalid ledger")
    seen = set()
    durations = {}
    duplicates = invalid = 0
    for epoch, attack, start, end in rows:
        if (type(epoch) is not int or epoch != generation
                or type(attack) is not int or not 0 <= attack < expected):
            invalid += 1
            continue
        if attack in seen:
            duplicates += 1
            durations.pop(attack, None)
            continue
        seen.add(attack)
        if type(start) is not int or type(end) is not int or end < start:
            invalid += 1
            continue
        durations[attack] = end - start

    values = sorted(durations.values())
    count = len(values)

    def rank(percent):
        return values[(percent * count - 1) // 100] if count else None

    center = median(values) if count else None
    return {
        "expected": expected,
        "matched": count,
        "missing": expected - len(seen),
        "invalid": invalid,
        "duplicates": duplicates,
        "median_us": center,
        "p95_us": rank(95),
        "p99_us": rank(99),
        "max_us": rank(100),
        "jitter_us": rank(99) - center if count else None,
    }


def electrical_limits(report, uncertainty_us, dropouts, xruns):
    """Check electrical statistics only. Other validity controls remain required."""
    return (
        report["expected"] == report["matched"] == 1000
        and report["invalid"] == report["duplicates"] == report["missing"] == 0
        and dropouts == xruns == 0
        and type(uncertainty_us) is int
        and 0 <= uncertainty_us <= 500
        and report["p95_us"] + uncertainty_us <= 15000
        and report["p99_us"] + uncertainty_us <= 20000
    )


def align(rows, anchors, *, diagnostic=False):
    """Interpolate monotonic timestamps inside the observed SDL clock range."""
    from bisect import bisect_right

    if len(anchors) < 2:
        raise ValueError("Insufficient clock anchors")
    centers, offsets, widths = [], [], []
    for before, after, mono in anchors:
        center = (before + after) // 2
        if before > after or (centers and not 0 < center - centers[-1] <= 1000000000):
            raise ValueError("Invalid clock bracket or missing anchor")
        if centers and mono <= centers[-1] + offsets[-1]:
            raise ValueError("Monotonic clock regression")
        centers.append(center)
        offsets.append(mono - center)
        widths.append((after - before + 1) // 2)
    residuals = []
    for i in range(1, len(centers) - 1):
        span = centers[i+1] - centers[i-1]
        drift = (offsets[i+1] - offsets[i-1]) * (centers[i] - centers[i-1])
        error = abs((offsets[i] - offsets[i-1]) * span - drift)
        residuals.append((error + span - 1) // span)
    spread = max(offsets) - min(offsets)
    step = max(abs(b - a) for a, b in zip(offsets, offsets[1:]))
    if max(widths) + step > 500000:
        raise ValueError("Clock discontinuity or excessive bracket width")
    within = max(widths) + spread <= 500000
    if not within and not diagnostic:
        raise ValueError(f"Clock offset range {spread} ns plus bracket half-width "
                         f"{max(widths)} ns exceeds 500000 ns (largest step {step} ns)")
    for row in rows:
        tick = row["raw_ns"]
        if not centers[0] <= tick <= centers[-1]:
            raise ValueError("Input outside clock anchors")
        i = min(bisect_right(centers, tick), len(centers) - 1)
        span = centers[i] - centers[i-1]
        drift = (offsets[i] - offsets[i-1]) * (tick - centers[i-1])
        row["aligned_ns"] = tick + offsets[i-1] + (drift + span // 2) // span
    return {"anchors": len(centers), "max_half_width_ns": max(widths),
            "max_residual_ns": max(residuals, default=None), "offset_range_ns": spread, "max_step_ns": step, "within_budget": within}


def compare_schedule(rows, ledger):
    """Check order and timing against the synthetic probe's retained ledger."""
    expected = [lane for attack in ledger for lane in attack["lanes"]]
    if len(ledger) != 1000 or not expected or len(rows) != len(expected):
        raise ValueError(f"Expected {len(expected)} lane attacks, observed {len(rows)}")
    if any(r["generation"] != 1 or r["lane"] != lane
           for r, lane in zip(rows, expected)):
        raise ValueError("Unexpected retry or lane sequence")
    start = rows[0]["capture_us"]
    position = matched = split = deviation = 0
    wide = max_capture = max_frames = 0
    for attack in ledger:
        size = len(attack["lanes"])
        chord = rows[position:position + size]
        position += size
        times = [e["capture_us"] for e in chord]
        spread = max(times) - min(times)
        max_capture = max(max_capture, spread)
        wide += spread > 100
        delta = abs(chord[0]["capture_us"] - start - attack["at_us"])
        deviation = max(deviation, delta)
        if all(e["complete"] and e["block"] for e in chord):
            matched += 1
            blocks = [e["block"] for e in chord]
            first = min(blocks)
            if max(blocks) - first > 1:
                split += 1
                max_frames = None
            elif max_frames is not None:
                width = next(e["block_frames"] for e in chord if e["block"] == first)
                frames = [e["offset_frames"] + (e["block"] - first) * width for e in chord]
                max_frames = max(max_frames, max(frames) - min(frames))
    return {"matched_attacks": matched, "incomplete_attacks": len(ledger) - matched,
            "wide_chords": wide, "max_capture_spread_us": max_capture,
            "max_frame_spread": max_frames, "split_chords": split, "max_relative_deviation_us": deviation}


def software(lines, ledger=None, *, diagnostic=False, profile=None, pilot_gaps=None):
    """Report stages for observed attacks only, grouped by retry generation."""
    import csv
    import re

    import profiler

    lines = list(lines)
    output = None
    if lines and lines[0].startswith("# output="):
        node, before, after, error = map(int, lines.pop(0)[9:].split(","))
        output = dict(node=node, before=before, after=after, error=error)
    anchors = []
    for line in lines:
        if not line.startswith("# anchor="):
            break
        anchors.append(tuple(map(int, line[9:].split(","))))
    formats = []
    for line in lines[len(anchors):]:
        if not line.startswith("# format="):
            break
        block, num, den, frames, rate, *limits = map(int, line[9:].split(","))
        if len(limits) > 1 or (limits and limits[0] < frames) or rate != 48000:
            raise ValueError("Unsupported or unknown stream configuration")
        if (not formats and block != 1) or (formats and block <= formats[-1]["first_block"]):
            raise ValueError("Invalid format sequence")
        if min(num, den, frames) <= 0 or rate < 0:
            raise ValueError("Invalid audio format")
        formats.append({"first_block": block, "graph_tick_seconds": [num, den],
                        "stream_frames": frames, "max_stream_frames": limits[0] if limits else frames, "stream_hz": rate or None})
    lines = lines[len(anchors)+len(formats):]
    stalls = []
    for line in lines:
        if not line.startswith("# stall="):
            break
        begin, end = map(int, line[8:].split(","))
        if end <= begin or (stalls and begin < stalls[-1][1]):
            raise ValueError("Invalid stall interval")
        stalls.append((begin, end))
    lines = lines[len(stalls):]
    if len(lines) < 3 or lines[-1] != f"# events={len(lines)-3} dropped=0\n":
        raise ValueError("Incomplete latency trace")
    counters = re.fullmatch(r"# skipped=(\d+) rejected=(\d+) voice_loss=(\d+)(?: start_us=(\d+) warmup_skips=(\d+))?"
                            r"(?: late_audition=(\d+) late_endpoint=(\d+) late_bgm=(\d+)"
                            r" deferred_input=(\d+) deferred_bgm=(\d+))?\n", lines.pop(-2))
    if not counters:
        raise ValueError("Missing callback counters")
    records = []
    for index, row in enumerate(csv.DictReader(lines[:-1])):
        event = {key: int(value) for key, value in row.items()}
        if event["id"] != index or event["generation"] < 1:
            raise ValueError("Invalid event ID")
        if records and event["generation"] < records[-1]["generation"]:
            raise ValueError("Generation regression")
        if not {"raw_ns", "sdl_before_ns", "sdl_after_ns", "monotonic_ns"} <= event.keys():
            raise ValueError("Missing input clock samples")
        if event["sdl_after_ns"] < event["sdl_before_ns"]:
            raise ValueError("Clock regression")
        records.append(event)
    if len(records) != len(lines) - 2:
        raise ValueError("Missing event")
    result = {"counters": {"skipped": int(counters[1]), "rejected": int(counters[2]), "voice_loss": int(counters[3])}}
    if counters[6] is not None:
        names = ("late_audition", "late_endpoint", "late_bgm", "deferred_input", "deferred_bgm")
        result["counters"].update(zip(names, map(int, counters.groups()[5:])))
    if formats:
        result["audio"] = {"requested_frames": 256, "requested_hz": 48000,
                           "history": formats, "changed": len(formats) > 1}
    if anchors:
        result["clock"] = align(records, anchors, diagnostic=diagnostic)
        for event in records:
            event["capture_us"] = event["aligned_ns"] // 1000
    result.update(_stages(records))
    if counters[4] is not None:
        start = int(counters[4])
        warmup = int(counters[5])
        if warmup > int(counters[1]):
            raise ValueError("Inconsistent warmup counters")
        if start:
            result["counters"].update(warmup_skips=warmup,
                                      measured_skips=int(counters[1]) - warmup)
            measured = [e for e in records if e["capture_us"] >= start]
            result["measured"] = _stages(measured)
            if ledger is not None:
                result["schedule"] = compare_schedule(measured, ledger)
    if ledger is not None and "schedule" not in result:
        raise ValueError("No callback phase information")
    if stalls:
        result["stall"] = _stages(e for e in records if any(
            begin <= e["capture_us"] < end for begin, end in stalls))
    issues = []
    if not result.get("clock", {}).get("within_budget"):
        issues.append("unverified_clock")
    if len(formats) != 1 or formats[0]["max_stream_frames"] - formats[0]["stream_frames"] > 1:
        issues.append("unverified_format")
    counts = result["counters"]
    if counts.get("measured_skips", counts["skipped"]) or counts["rejected"] or counts["voice_loss"]:
        issues.append("callback_or_command_loss")
    if ledger is None:
        issues.append("no_ledger")
    else:
        check = result["schedule"]
        if check["incomplete_attacks"] or check["wide_chords"] or check["split_chords"]:
            issues.append("incomplete_or_spread_attack")
        if any(result["measured"]["1"][stage]["matched"] != len(measured)
               for stage in ("delivery", "dispatch", "queue", "graph", "estimated")):
            issues.append("incomplete_stages")
    if output is not None:
        result["output"] = output
        if not profiler.ordinary(output):
            issues.append("unverified_output_policy")
    if profile is not None:
        if not output or not anchors or not records or not counters[4]:
            raise ValueError("Missing profiler correlation data")
        observed = profiler.observations(
            profiler.cycles(profile), output["node"], anchors[0][2] // 1000,
            int(counters[4]), max(r["consumed_us"] for r in records), anchors[-1][2] // 1000)
        result["profiler"] = observed
        if observed["peak"]:
            issues.append("follower_xruns")
        if not observed["covered"]:
            issues.append("incomplete_profiler")
    result["valid"] = not issues
    result["pilot_gaps"] = pilot_gaps
    result["software_checks_passed"] = profiler.software_checks(result, pilot_gaps)
    result["issues"] = issues
    return result


def _stages(records):
    from itertools import groupby

    result = {}
    for generation, group in groupby(records, key=lambda e: e["generation"]):
        rows = list(group)
        stages = {key: [] for key in ("delivery", "dispatch", "queue",
                                      "graph", "estimated")}
        rejected = incomplete = unsubmitted = 0
        for i, e in enumerate(rows):
            def add(stage, start, end):
                stages[stage].append((generation, i, start, end))

            add("delivery", e["capture_us"], e["dispatch_us"])
            if not e["enqueue_us"]:
                unsubmitted += 1
                continue
            add("dispatch", e["dispatch_us"], e["enqueue_us"])
            if not e["accepted"]:
                rejected += 1
                continue
            if not e["consumed_us"]:
                continue
            add("queue", e["enqueue_us"], e["consumed_us"])
            if not e["complete"]:
                incomplete += 1
                continue
            if not 0 <= e["offset_frames"] < e["block_frames"]:
                raise ValueError("Invalid frame offset")
            add("graph", 0, e["graph_delay_us"])
            offset = (e["offset_frames"] * 1000000 + 24000) // 48000
            add("estimated", e["capture_us"], e["block_presentation_us"] + offset)
        def stage_report(values):
            report = summarize(generation, len(rows), values)
            report["observed"] = report.pop("expected")
            return report

        result[str(generation)] = {
            "max_half_width_ns": max((e["sdl_after_ns"] - e["sdl_before_ns"] + 1) // 2
                                     for e in rows),
            "rejected": rejected, "incomplete": incomplete, "unsubmitted": unsubmitted,
            **{key: stage_report(values)
               for key, values in stages.items()},
        }
    return result


if __name__ == "__main__":
    import json
    import sys

    import argparse

    parser = argparse.ArgumentParser()
    parser.add_argument("--ledger", type=argparse.FileType("r"))
    parser.add_argument("--diagnostic", action="store_true",
                        help="Report slow clock drift even outside the uncertainty budget")
    parser.add_argument("--profiler", type=argparse.FileType("r"))
    parser.add_argument("--pilot-gaps", type=int, help="Gap count from a complete independent pilot check")
    args = parser.parse_args()
    print(json.dumps(software(sys.stdin, json.load(args.ledger) if args.ledger else None,
                              diagnostic=args.diagnostic, profile=args.profiler, pilot_gaps=args.pilot_gaps),
                     indent=2))
