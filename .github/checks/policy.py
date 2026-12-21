"""Validate PR evidence. This checks format, not the truth of review claims."""

import json
import os
import re
import subprocess
from pathlib import Path


def outside_fences(body):
    fence = None
    for line in body.splitlines():
        if fence:
            if fence.fullmatch(line):
                fence = None
        elif match := re.match(r"^ {0,3}(`{3,}|~{3,})", line):
            marker = match[1]
            fence = re.compile(r" {0,3}" + marker + marker[0] + r"*\s*")
        else:
            yield line


def validate(title, body, head, files, lookup):
    if not re.fullmatch(r"(feat|fix|refactor|perf|docs|test|chore|ci)(\([^)]+\))?!?: \S.*", title):
        raise ValueError("Use a Conventional Commit title from CONTRIBUTING.md")

    body = re.sub(r"<!--.*?-->", "", body.replace("\r\n", "\n"), flags=re.S)
    body = "\n".join(outside_fences(body))
    sections = re.split(r"^## +(.*?) *$", body, flags=re.M)
    keys = sections[1::2]
    if keys != ["Goal", "Related work", "Verification", "Review"]:
        raise ValueError("Use the four PR template headings in order")
    goal, related, verification, review = map(str.strip, sections[2::2])
    if not goal or not verification:
        raise ValueError("Describe the goal and verification results")

    issues = set()
    for line in related.splitlines():
        if not line.strip():
            continue
        match = re.fullmatch(r"(?:Closes|Refs) #([1-9][0-9]*)", line.strip())
        if not match:
            raise ValueError("Use one Closes #N or Refs #N per line")
        issues.add(int(match[1]))
    if not issues:
        raise ValueError("Link a repository issue")

    fields = review.splitlines()
    if len(fields) < 3 or fields[1].strip() != f"Revision: {head}":
        raise ValueError(f"Provide Reviewer, Revision: {head} and a review summary")
    reviewer = fields[0].removeprefix("Reviewer: ")
    if not files or not fields[0].startswith("Reviewer: "):
        raise ValueError("Missing changed files or reviewer")
    if reviewer == "self":
        if any(path not in {"README.md", "docs/client-design.md",
                            "docs/native-architecture.md", "docs/bms-client-comparison.md"}
               for path in files):
            raise ValueError("Independent review required for these paths")
    elif re.fullmatch(r"(?:gpt|codex)-[\w.-]+", reviewer):
        if not re.fullmatch(r"Role swap: [0-9]{4}-[0-9]{2}-[0-9]{2} \S.*", fields.pop(2)):
            raise ValueError("Document owner consent date and scope after Revision")
    elif not re.fullmatch(r"claude-opus-[\w.-]+", reviewer):
        raise ValueError("Record the exact Opus or Codex model ID")
    if not any(line.strip() for line in fields[2:]):
        raise ValueError("Summarize the review and dispositions")

    for number in sorted(issues):
        issue = lookup(number)
        if issue.get("repository_url", "").lower() != "https://api.github.com/repos/izu-san/septone":
            raise ValueError(f"#{number} is not a local issue")
        if "pull_request" in issue:
            raise ValueError(f"#{number} is a PR, not an issue")


def lookup_issue(number):
    return json.loads(subprocess.check_output(
        ["gh", "api", f"repos/{os.environ['GITHUB_REPOSITORY']}/issues/{number}"]
    ))


if __name__ == "__main__":
    pr = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_text())["pull_request"]
    head = pr["head"]["sha"]
    revisions = f"{pr['base']['sha']}...{head}"
    subprocess.run(["git", "diff", "--check", revisions], check=True)
    paths = subprocess.check_output(
        ["git", "diff", "--no-renames", "--name-only", "-z", revisions]
    ).decode(errors="replace").split("\0")[:-1]
    validate(pr["title"], pr["body"] or "", head, paths, lookup_issue)
