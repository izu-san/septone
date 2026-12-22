"""Compare every RGB pixel and every visible destination in draw order."""

from collections import Counter

from PIL import ImageChops


def keyed(layers):
    counts = Counter()
    result = {}
    for layer in layers:
        name = layer["id"]
        counts[name] += 1
        result[f"{name}#{counts[name]}"] = layer
    return result


def compare(a, expected, b, actual):
    if a.size != b.size or a.mode != "RGB" or b.mode != "RGB":
        raise ValueError("expected matching RGB frames")
    diff = {}
    red, green, blue = ImageChops.difference(a, b).split()
    peak = ImageChops.lighter(red, ImageChops.lighter(green, blue))
    w, h = a.size
    pixels = {}
    for y in range(3):
        for x in range(3):
            tile = peak.crop(
                (x * w // 3, y * h // 3, (x + 1) * w // 3, (y + 1) * h // 3)
            )
            count = sum(tile.histogram()[3:])
            if count:
                pixels[f"{x},{y}"] = count
    if pixels:
        diff["pixels"] = pixels

    left, right = keyed(expected), keyed(actual)
    for key, first, second in (("missing", left, right), ("extra", right, left)):
        if names := sorted(first.keys() - second.keys()):
            diff[key] = names
    if [k for k in left if k in right] != [k for k in right if k in left]:
        diff["order"] = True
    for k, obj in left.items():
        if k not in right:
            continue
        other = right[k]
        changes = {}
        for field in sorted(obj.keys() | other.keys()):
            old, new = obj.get(field), other.get(field)
            if (
                field == "box"
                and isinstance(old, list)
                and isinstance(new, list)
                and len(old) == len(new) == 4
                and all(abs(x - y) <= 0.5 for x, y in zip(old, new, strict=True))
            ):
                continue
            if old != new:
                changes[field] = [old, new]
        if changes:
            diff.setdefault("changed", {})[k] = changes
    return diff
