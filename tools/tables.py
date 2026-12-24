"""Prepare a local SP song browser. No song assets are downloaded."""
import argparse
import hashlib
import fcntl
from contextlib import contextmanager
from http.client import HTTPException
import json
import os
from pathlib import Path
import re
import sys
import tempfile
from urllib.parse import urljoin, urlsplit
from urllib.request import build_opener, HTTPRedirectHandler, Request

SOURCES = {
    "Insane BMS": "https://miraiscarlet.github.io/bms/table/genocide_insane/header_insane.json",
    "Overjoy": "https://darksabun.club/table/archive/old-overjoy/header.json",
    "Third Generation Overjoy": "https://rattoto10.github.io/second_table/overjoy_header.json",
    "NEW GENERATION Insane": "https://rattoto10.github.io/second_table/insane_header.json",
    "Satellite": "https://stellabms.xyz/sl/header.json",
    "Stella": "https://stellabms.xyz/st/header.json",
    "Solar": "https://stellabms.xyz/so/header.json",
    "Supernova": "https://stellabms.xyz/sn/header.json",
    "Delay-joy": "https://lets-go-time-hell.github.io/Delay-joy-table/header.json",
    "16th Stream": "https://lets-go-time-hell.github.io/code-stream-table/header.json",
    "Dystopia": "https://monibms.github.io/Dystopia/dystopia_header.json",
    "EnduranceDT": "https://harae09.github.io/header.json",
    "LN": "https://flowermaster.web.fc2.com/lrnanido/gla/header.json",
    "Scramble": "https://egret9.github.io/Scramble/header.json",
    "Scratch (3rd)": "https://minddnim.web.fc2.com/sara/3rd_hard/json/header.json",
    "Normal Scratch (3rd)": "https://minddnim.web.fc2.com/sara/3rd_normal/json/header.json",
}
LIMIT = 16 * 1024 * 1024


class Publisher(HTTPRedirectHandler):
    def __init__(self, header, legacy=False):
        self.origin = urlsplit(header).hostname
        self.fc2 = self.origin in {"flowermaster.web.fc2.com", "minddnim.web.fc2.com"}
        self.legacy = legacy
        self.hosts = {urlsplit(header).netloc.lower(), "script.google.com",
                      "script.googleusercontent.com"}

    def check(self, url):
        parts = urlsplit(url)
        if self.fc2 and parts.netloc.lower() != self.origin:
            raise ValueError("unexpected FC2 host")
        if self.fc2 and parts.scheme == "http":
            if self.legacy:
                return url
            raise ValueError("unauthenticated FC2 feed requires --legacy-http")
        if parts.scheme != "https" or parts.netloc.lower() not in self.hosts:
            raise ValueError("unexpected table URL")
        return url

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return super().redirect_request(req, fp, code, msg, headers, self.check(newurl))


def fetch(url, publisher):
    request = Request(publisher.check(url), headers={"User-Agent": "Septone/1.0"})
    with build_opener(publisher).open(request, timeout=20) as response:
        data = response.read(LIMIT + 1)
    if len(data) > LIMIT:
        raise ValueError("response too large")
    return json.loads(data.decode("utf-8-sig"))


def label(value, limit=512):
    if type(value) is int:
        value = str(value)
    if not isinstance(value, str):
        raise ValueError("invalid field")
    value = re.sub(r'[\x00-\x1f\x7f]', ' ', value).strip()
    if not value or len(value.encode()) > limit:
        raise ValueError("empty or oversized field")
    return value


def normalize(rows, order, stream=False):
    if (not isinstance(rows, list) or not 1 <= len(rows) <= 50000
            or not isinstance(order, list)):
        raise ValueError("invalid table")
    levels = {str(key): [] for key in order}
    for row in rows:
        if not isinstance(row, dict) or not isinstance(row.get("title"), str):
            raise ValueError("invalid chart")
        sha = row.get("sha256")
        if (stream and sha in (None, "") and isinstance(row.get("md5"), str)
                and len(row["md5"]) == 64):
            sha = row["md5"]
        digest = row.get("md5") if sha in (None, "") else sha
        if not isinstance(digest, str) or not re.fullmatch(
                r"[a-fA-F0-9]{64}" if sha else r"[a-fA-F0-9]{32}", digest):
            raise ValueError("invalid chart hash")
        level = label(row["level"])
        levels.setdefault(level, []).append({
            "level": level, "title": label(row["title"], 502),
            "sha256" if sha else "md5": digest.lower()
        })
    return [row for group in levels.values() for row in group]


def courses(groups):
    """Flatten header groups in publisher order without losing repeated slots."""
    if not isinstance(groups, list):
        raise ValueError("invalid course list")
    result = []
    for group in groups:
        for entry in group if isinstance(group, list) else [group]:
            if not isinstance(entry, dict) or not isinstance(entry.get("name"), str):
                raise ValueError("invalid course")
            key = "md5" if entry.get("sha256") in (None, [], "") else "sha256"
            songs = entry.get(key)
            rules = entry.get("constraint", [])
            if isinstance(rules, list):
                rules = [r for r in rules if r != ""]  # Empty publisher padding.
            if (not isinstance(songs, list) or not 1 <= len(songs) <= 64
                    or not isinstance(rules, list) or len(rules) > 32
                    or not all(isinstance(r, str) and re.fullmatch(
                        r"[a-zA-Z0-9_-]{1,64}", r) for r in rules)):
                raise ValueError("invalid course slots or constraints")
            pattern = r"[a-fA-F0-9]{64}" if key == "sha256" else r"[a-fA-F0-9]{32}"
            if not all(isinstance(h, str) and re.fullmatch(pattern, h) for h in songs):
                raise ValueError("invalid course digest")
            result.append({"name": label(entry["name"], 502), "constraint": rules,
                           key: [h.lower() for h in songs]})
    return result


def refresh(url, legacy):
    publisher = Publisher(url, legacy)
    header = fetch(url, publisher)
    if not isinstance(header, dict) or not isinstance(header.get("data_url"), str):
        raise ValueError("invalid header")
    target = urljoin(url, header["data_url"])
    rows = fetch(re.sub("^http:", "https:", target), publisher)
    return {"rows": normalize(rows, header.get("level_order", []),
                              url == SOURCES.get("16th Stream")),
            "course": courses(header.get("course", []))}


def stamp(info):
    return [info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns]


def hash_chart(path, expected):
    md5 = hashlib.md5(usedforsecurity=False)
    sha = hashlib.sha256()
    with open(path, "rb") as chart:
        if stamp(os.fstat(chart.fileno())) != expected:
            raise OSError(f"chart replaced: {path}")
        while block := chart.read(65536):
            md5.update(block)
            sha.update(block)
            if chart.tell() % (8 * 1024 * 1024) == 0:
                print(f"Hashing chart: {chart.tell() // 1048576} MiB")
        if stamp(os.fstat(chart.fileno())) != expected:
            raise OSError(f"chart changed: {path}")
    return [md5.hexdigest(), sha.hexdigest()]


def scan(folder, previous, index, hashes):
    with os.scandir(folder) as entries:
        for entry in entries:
            if entry.is_dir(follow_symlinks=False):
                scan(entry.path, previous, index, hashes)
            elif (entry.is_file(follow_symlinks=False) and
                  Path(entry.name).suffix.lower() in {".bms", ".bme", ".bml", ".pms", ".bmson"}):
                key = os.fsencode(entry.path).hex()
                if len(key) > 8190:
                    raise ValueError("chart path too long")
                if key in index:
                    continue
                if len(index) % 500 == 0:
                    print(f"Scanning charts: {len(index)}")
                version = stamp(entry.stat(follow_symlinks=False))
                saved = previous.get(key)
                if (isinstance(saved, list) and len(saved) == 2 and saved[0] == version
                        and isinstance(saved[1], list) and len(saved[1]) == 2
                        and re.fullmatch("[0-9a-f]{32}", str(saved[1][0]))
                        and re.fullmatch("[0-9a-f]{64}", str(saved[1][1]))):
                    pair = saved[1]
                else:
                    pair = hash_chart(entry.path, version)
                if stamp(os.stat(entry.path, follow_symlinks=False)) != version:
                    raise OSError(f"chart changed: {entry.path}")
                index[key] = [version, pair]
                for digest in pair:
                    hashes[digest] = min(key, hashes.get(digest, key))


def read_json(path):
    try:
        with path.open("rb") as f:
            return json.load(f)
    except FileNotFoundError:
        return {}


@contextmanager
def writer(output):
    output.mkdir(parents=True, exist_ok=True)
    fd = os.open(output, os.O_DIRECTORY)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield
    finally:
        os.close(fd)


def register(output, folder, additions, legacy=False, offline=False):
    with writer(output):
        settings = registrations(output, additions)
        if folder is not None:
            settings["songs"] = str(folder.resolve(strict=True))
            settings.pop("extra", None)
        return prepare(output, SOURCES | settings["tables"], settings.get("songs"), legacy,
                       offline, settings)


def registrations(output, additions=()):
    config = output / "library.json"
    if config.is_symlink() or (config.exists() and not config.is_file()):
        raise ValueError("Expected a regular library.json")
    settings = read_json(config)
    if (not isinstance(settings, dict) or not isinstance(settings.get("tables", {}), dict)
            or ("songs" in settings and (not isinstance(settings["songs"], str)
                                         or not Path(settings["songs"]).is_absolute()))):
        raise ValueError("invalid library.json")
    custom = settings.setdefault("tables", {})
    for name, url in [*custom.items(), *additions]:
        if (not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", name) or name in SOURCES
                or custom.get(name, url) != url):
            raise ValueError(f"invalid or conflicting table ID: {name}")
        if not isinstance(url, str):
            raise ValueError("invalid table URL")
        parts = urlsplit(url)
        if (parts.scheme != "https" or not parts.hostname or parts.username is not None
                or parts.port == 0 or parts.netloc.endswith(":")
                or parts.fragment or any(c.isspace() for c in url)):
            raise ValueError(f"expected HTTPS header URL for {name}")
        custom[name] = url
    extra = settings.get("extra", [])
    if (settings.keys() - {"songs", "extra", "tables", "local"} or
            not isinstance(extra, list) or
            any(not isinstance(x, str) or not Path(x).is_absolute() for x in extra)):
        raise ValueError("invalid library.json")
    return settings


def revision(settings):
    return hashlib.sha256(json.dumps(settings).encode()).hexdigest()


def source_id(url):
    host = re.sub("[^A-Za-z0-9_-]", "-", urlsplit(url).hostname or "Table")
    return host[:40] + "-" + hashlib.sha256(url.encode()).hexdigest()[:16]


def apply(output, roots, urls, offline, expected=None):
    with writer(output):
        original = registrations(output)
        if expected is not None and revision(original) != expected:
            raise ValueError("Registrations changed. Reopen the library.")
        known = original["tables"]
        additions = []
        for item in urls:
            # Preserve CLI aliases even when they share a URL.
            name, url = item if isinstance(item, list) else ("", item)
            if name:
                if known.get(name) != url:
                    raise ValueError("Unknown table registration")
            else:
                name = next((key for key, value in known.items() if value == url), "")
                if (not name and url in SOURCES.values()) or any(u == url for _, u in additions):
                    raise ValueError(f"Duplicate table URL: {url}")
            additions.append((name or source_id(url), url))
        registrations(output, additions)
        settings = dict(tables=dict(additions), local=True)
        if len(settings["tables"]) != len(urls):
            raise ValueError("Conflicting table IDs")
        for name in ["library.json", "tables.tsv", "index.json",
                     *(key + ".json" for key in SOURCES),
                     *("custom." + key + ".json" for key in settings["tables"])]:
            path = output / name
            if path.is_symlink() or (path.exists() and not path.is_file()):
                raise ValueError(f"Expected a regular file for {name}")
            if (name != "library.json" and path.exists()
                    and not (output / "library.json").exists()):
                raise ValueError("Choose a private library directory without unrelated files")
        if roots:
            if not all(Path(x).is_absolute() for x in roots):
                raise ValueError("Use absolute folders")
            paths = [str(Path(x).resolve(strict=True)) for x in roots]
            if len(set(paths)) != len(paths):
                raise ValueError("Duplicate folder")
            settings.update(songs=paths[0], extra=paths[1:])
        return prepare(output, SOURCES | settings["tables"], settings.get("songs"),
                       False, offline, settings)


def local_label(raw, limit):
    name = raw.decode(errors="replace")
    clean = re.sub(r'[\x00-\x1f\x7f]', ' ', name)
    return clean.encode()[:limit].decode(errors="ignore").strip() or "?"


def publish(path, data, limit=LIMIT):
    if limit and len(data) > limit:
        raise ValueError("output too large")
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        temp = Path(f.name)
        try:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
            f.close()
            temp.replace(path)
        finally:
            temp.unlink(missing_ok=True)


def load_table(url, cache, legacy, offline):
    if not offline:
        try:
            rows = refresh(url, legacy)
        except (OSError, HTTPException, ValueError, KeyError, RecursionError, OverflowError) as error:
            print(f"{cache.name}: {error}", file=sys.stderr)
        else:
            try:
                publish(cache, json.dumps(rows, ensure_ascii=False).encode())
            except (OSError, ValueError) as error:
                print(f"{cache.name}: cache write failed ({error})", file=sys.stderr)
                return rows, False
            return rows, True
    try:
        with cache.open("rb") as f:
            data = f.read(LIMIT + 1)
        if len(data) > LIMIT:
            raise ValueError("oversized cache")
        cached = json.loads(data)
        if not isinstance(cached, dict):
            raise ValueError("invalid table cache")
        rows = {"rows": normalize(cached["rows"], []),
                "course": courses(cached["course"])}
    except (OSError, ValueError, KeyError, RecursionError) as error:
        print(f"{cache.name}: no valid cache ({error})", file=sys.stderr)
        return None, False
    print(f"{cache.name}: using cached rows", file=sys.stderr)
    return rows, offline


def recover(lines):
    """Rebuild normalized built-in metadata without trusting old path matches."""
    rows, grades = [], []
    for line in lines:
        _, level, title, digest, path = line.split("\t")
        if path.startswith("course:"):
            data = json.loads(path[7:])
            if not isinstance(data, dict) or set(data) != {"constraint", "songs"}:
                raise ValueError("Invalid course payload")
            slots = [slot[0] for slot in data["songs"]]
            key = "md5" if len(slots[0]) == 32 else "sha256"
            grade = {"name": title, "constraint": data["constraint"], key: slots}
            if hashlib.sha256(json.dumps(grade, sort_keys=True).encode()).hexdigest() != digest:
                raise ValueError("Cannot recover course. Refresh online.")
            grades.append(grade)
        else:
            key = "md5" if len(digest) == 32 else "sha256"
            rows.append({"level": level, "title": title, key: digest})
    return {"rows": normalize(rows, []), "course": courses(grades)}


def prepare(output, sources, folder, legacy=False, offline=False, settings=None):
    hashes, index = {}, {}
    if folder:
        try:
            previous = read_json(output / "index.json")
        except (ValueError, RecursionError):
            previous = {}
        for number, root in enumerate([folder, *(settings or {}).get("extra", [])], 1):
            print(f"Scanning folder {number}")
            scan(Path(root).absolute(), previous if isinstance(previous, dict) else {}, index, hashes)
    output.mkdir(parents=True, exist_ok=True)
    local = (settings or {}).get("local", False)
    limit = 4 * LIMIT if local else LIMIT
    snapshot = output / "tables.tsv"
    visible = {}
    if local and snapshot.exists():
        if snapshot.stat().st_size > limit:
            raise ValueError("Oversized snapshot")
        for line in snapshot.read_text(encoding="utf8").split("\n"):
            if line:
                if line.count("\t") != 4:
                    raise ValueError("Unrecognized snapshot. Choose a private library directory.")
                name = line.split("\t", 1)[0]
                if name in sources:
                    visible.setdefault(name, []).append(line)
    complete = True
    failures = []
    lines = []
    size = 0

    def append(line):
        nonlocal size
        size += len(line.encode())
        if size > limit or len(lines) >= (200000 if local else 50000):
            raise ValueError("snapshot too large")
        lines.append(line)

    # Mark a fresh directory before any cache can be published. A cancelled
    # first refresh must not leave its own caches looking like foreign files.
    if local and not (output / "library.json").exists():
        publish(output / "library.json", b'{"tables": {}}')
    if settings is not None:
        publish(output / "index.json", json.dumps(index).encode(), limit=None)
    for name, url in sources.items():
        prefix = "custom." if name not in SOURCES and settings is not None else ""
        cache = output / (prefix + name + ".json")
        print(f"Reading {name}")
        rows, success = load_table(url, cache, legacy, offline)
        complete &= success
        if not success:
            failures.append(name if name in SOURCES else url)
            if local and not rows and name in visible:
                if name not in SOURCES:
                    raise ValueError(f"No cache for {name}. Refresh online or remove source.")
                rows = recover(visible[name])
        rows, grades = (rows["rows"], rows["course"]) if rows is not None else ([], [])
        matched = 0
        for row in rows:
            digest = row.get("sha256") or row["md5"]
            path = hashes.get(digest, "-")
            if path != "-":
                matched += 1
                path = "table:" + path
            append(f"{name}\t{row['level']}\t{row['title']}\t{digest}\t{path}\n")
        level = "Courses"
        levels = {row["level"] for row in rows}
        while level in levels:
            level += "+"
        for grade in grades:
            identity = hashlib.sha256(json.dumps(grade, sort_keys=True).encode()).hexdigest()
            songs = grade.get("sha256") or grade["md5"]
            payload = json.dumps({"constraint": grade["constraint"],
                                  "songs": [[h, hashes.get(h, "-")] for h in songs]},
                                 separators=(",", ":"))
            append(f"{name}\t{level}\t{grade['name']}\t{identity}\tcourse:{payload}\n")
        print(f"{name}: {matched}/{len(rows)}")
    if local:
        for key, (_, (_, digest)) in sorted(index.items()):
            if hashes[digest] != key:
                continue
            parent, filename = os.path.split(bytes.fromhex(key))
            group = local_label(os.path.basename(parent), 450)
            group += " " + hashlib.sha256(parent).hexdigest()[:12]
            append(f"Local songs\t{group}\t{local_label(filename, 502)}\t{digest}\t{key}\n")
        if not lines:
            append("Empty library\tNo charts\tF6 to manage library\t" + "0" * 64 + "\t-\n")
    data = "".join(lines).encode()
    if len(data) > limit:
        raise ValueError("snapshot too large")
    if settings is not None:
        publish(output / "library.json", json.dumps(settings).encode())
    if lines:
        publish(snapshot, data, limit)
    if failures:
        print(f"Saved. {len(failures)} cached or unavailable. Check " + failures[0])
    else:
        print(f"Saved {len(index)} charts and {len(sources)} tables")
    return complete


def client(output, request):
    try:
        if request != "list":
            apply(output, *json.loads(request))
        settings = registrations(output)
        roots = ([settings["songs"]] if "songs" in settings else [])
        print(json.dumps([roots + settings.get("extra", []),
                          list(settings["tables"].items()), revision(settings)]))
    except Exception as error:
        print(f"Library error: {error}")
        return 1
    return 0


if __name__ == "__main__" and sys.argv[1:2] == ["--client"]:
    sys.exit(client(Path(sys.argv[2]), sys.argv[3]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--songs", type=Path)
    parser.add_argument("--legacy-http", action="store_true",
                        help="allow unauthenticated HTTP for LN and both scratch tables")
    parser.add_argument("--table", nargs=2, action="append", default=[], metavar=("ID", "URL"))
    parser.add_argument("--offline", action="store_true", help="use cached table data")
    args = parser.parse_args()
    if args.legacy_http:
        print("Warning: FC2 tables may use unauthenticated HTTP", file=sys.stderr)
    try:
        success = register(args.output, args.songs, args.table, args.legacy_http, args.offline)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    sys.exit(0 if success else 1)
