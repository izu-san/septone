"""Print anonymized totals and reject incomplete runs."""

import json
import sys
from collections import Counter
from pathlib import Path

from route import entries, groups, route, sizes


def inventory(root, selected=None):
    if selected is None:
        selected = list(route())
    print(
        "size scene frames different missing extra changed order transitions pixels (row-major)"
    )
    for size in sizes:
        key = f"{size[0]}x{size[1]}"
        totals = {scene: Counter() for scene in entries}
        seen = set()
        for scene, frames in selected:
            count = totals[scene]
            for state in frames:
                name = state["name"]
                record = json.loads((root / key / f"{name}.diff.json").read_text())
                if (
                    record["size"] != list(size)
                    or record["state"] != state
                    or record["scene"] != scene
                    or name in seen
                ):
                    raise ValueError(f"mismatched frame {name}")
                seen.add(name)
                diff = record["diff"]
                count["frames"] += 1
                count["different"] += bool(diff)
                count["transitions"] += int("transition" in diff)
                count["order"] += bool(diff.get("order"))
                for field in ("missing", "extra", "changed"):
                    count[field] += len(diff.get(field, []))
                count.update(diff.get("pixels", {}))
        for scene, count in totals.items():
            keys = [
                "frames",
                "different",
                "missing",
                "extra",
                "changed",
                "order",
                "transitions",
            ]
            print(
                key,
                scene,
                *(count[k] for k in keys),
                *(count[f"{x},{y}"] for y in range(3) for x in range(3)),
            )


if __name__ == "__main__":
    selected = groups()
    inventory(Path(sys.argv[1]), selected)
