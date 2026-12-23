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


def software(lines):
    """Report stages for observed attacks only, grouped by retry generation."""
    import csv
    import re
    from itertools import groupby

    lines = list(lines)
    if len(lines) < 3 or lines[-1] != f"# events={len(lines)-3} dropped=0\n":
        raise ValueError("Incomplete latency trace")
    counters = re.fullmatch(r"# skipped=(\d+) rejected=(\d+) voice_loss=(\d+)\n", lines.pop(-2))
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

    print(json.dumps(software(sys.stdin), indent=2))
