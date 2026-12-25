"""Join a private pw-profiler -J capture to one Septone stream."""

import json
import os


def cycles(stream):
    """Read one object per line including the terminal empty object."""
    started = ended = False
    for line in stream:
        text = line.strip()
        if not started:
            if not text.startswith("["):
                raise ValueError("Missing profiler array")
            text = text[1:].strip()
            started = True
        if ended or not text.endswith((",", "]")):
            raise ValueError("Invalid profiler record")
        ended = text.endswith("]")
        item = json.loads(text[:-1])
        if not isinstance(item, dict) or (ended and item):
            raise ValueError("Invalid profiler object")
        if not ended:
            yield item
    if not ended:
        raise ValueError("Truncated profiler capture")


def observations(rows, node, begin, start, last, end):
    """Times are monotonic microseconds. Follower signal may stall on an xrun."""
    tick = first = previous = peak = baseline = None
    count = 0
    continuous = 0 <= node < 2**32-1 and begin <= start <= last <= end
    for row in rows:
        if row.get("type") == "clock":
            ns = row.get("nsec")
            tick = ns // 1000 if type(ns) is int else None
        if row.get("type") != "follower" or row.get("id") != node:
            continue
        if tick is None:
            continuous = False
            continue
        if not begin <= tick <= end:
            continue
        value = row.get("xrun_count")
        if (row.get("name") != "Septone" or type(value) is not int or value < 0
                or type(row["id"]) is not int):
            continuous = False
            continue
        if previous is None:
            first = tick
        elif not 0 < tick - previous <= 25000 or value < peak:
            continuous = False
        previous = tick
        peak = max(value, peak or 0)
        count += 1
        if tick <= start:
            baseline = value

    covered = continuous and baseline is not None and previous >= last + 100000
    return dict(covered=covered, samples=count, first_us=first, last_us=previous,
                peak=peak, warmup=baseline, delta=peak-baseline if covered else None)


def ordinary(output):
    reset = os.SCHED_RESET_ON_FORK
    before = output["before"]
    return (before & ~reset in (os.SCHED_IDLE, os.SCHED_OTHER)
            and output["after"] == (before & reset) | os.SCHED_OTHER
            and output["error"] == 0)


def software_checks(trace, pilot_gaps):
    """A caller must supply a separately verified, complete pilot observation."""
    profile = trace.get("profiler", {})
    return (trace["valid"] and profile.get("covered", False) and profile["peak"] == 0
            and ordinary(trace["output"]) and type(pilot_gaps) is int and pilot_gaps == 0)
