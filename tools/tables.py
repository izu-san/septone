"""Prepare a local SP song browser. No song assets are downloaded."""
import argparse
import hashlib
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
        self.hosts = {urlsplit(header).hostname, "script.google.com",
                      "script.googleusercontent.com"}

    def check(self, url):
        parts = urlsplit(url)
        if self.fc2 and parts.netloc != self.origin:
            raise ValueError("unexpected FC2 host")
        if self.fc2 and parts.scheme == "http":
            if self.legacy:
                return url
            raise ValueError("unauthenticated FC2 feed requires --legacy-http")
        if parts.scheme != "https" or parts.netloc not in self.hosts:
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


def refresh(url, legacy):
    publisher = Publisher(url, legacy)
    header = fetch(url, publisher)
    if not isinstance(header, dict) or not isinstance(header.get("data_url"), str):
        raise ValueError("invalid header")
    target = urljoin(url, header["data_url"])
    rows = fetch(re.sub("^http:", "https:", target), publisher)
    return normalize(rows, header.get("level_order", []), url == SOURCES["16th Stream"])


def scan(folder):
    with os.scandir(folder) as entries:
        for entry in entries:
            if entry.is_dir(follow_symlinks=False):
                yield from scan(entry.path)
            elif (entry.is_file(follow_symlinks=False) and
                  Path(entry.name).suffix.lower() in {".bms", ".bme", ".bml", ".pms"}):
                md5 = hashlib.md5(usedforsecurity=False)
                sha = hashlib.sha256()
                with open(entry.path, "rb") as chart:
                    while block := chart.read(65536):
                        md5.update(block)
                        sha.update(block)
                yield md5.hexdigest()
                yield sha.hexdigest()


def publish(path, data):
    if len(data) > LIMIT:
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


def prepare(output, sources, folder, legacy=False):
    hashes = set(scan(folder)) if folder else set()
    output.mkdir(parents=True, exist_ok=True)
    complete = True
    lines = []
    for name, url in sources.items():
        cache = output / (name + ".json")
        try:
            rows = refresh(url, legacy)
        except (OSError, HTTPException, ValueError, KeyError, RecursionError, OverflowError) as error:
            complete = False
            print(f"{name}: {error}", file=sys.stderr)
            try:
                with cache.open("rb") as f:
                    data = f.read(LIMIT + 1)
                if len(data) > LIMIT:
                    raise ValueError("oversized cache")
                rows = normalize(json.loads(data), [])
            except (OSError, ValueError, KeyError, RecursionError) as cache_error:
                print(f"{name}: no valid cache ({cache_error})", file=sys.stderr)
                continue
            print(f"{name}: using cached rows", file=sys.stderr)
        else:
            try:
                publish(cache, json.dumps(rows, ensure_ascii=False).encode())
            except (OSError, ValueError) as error:
                complete = False
                print(f"{name}: cache write failed ({error})", file=sys.stderr)
        matched = 0
        for row in rows:
            found = (row.get("sha256") or row.get("md5")) in hashes
            matched += found
            mark = "" if found else "[Missing] "
            lines.append(f"{name}\t{row['level']}\t{mark}{row['title']}\n")
            if len(lines) > 50000:
                raise ValueError("too many rows")
        print(f"{name}: {matched}/{len(rows)}")
    if lines:
        publish(output / "tables.tsv", "".join(lines).encode())
    return complete


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--songs", type=Path)
    parser.add_argument("--legacy-http", action="store_true",
                        help="allow unauthenticated HTTP for LN and both scratch tables")
    args = parser.parse_args()
    if args.legacy_http:
        print("Warning: FC2 tables may use unauthenticated HTTP", file=sys.stderr)
    sys.exit(0 if prepare(args.output, SOURCES, args.songs, args.legacy_http) else 1)
