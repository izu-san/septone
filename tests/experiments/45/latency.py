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
