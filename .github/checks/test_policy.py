import unittest
from pathlib import Path
from unittest.mock import Mock

from policy import validate

LOCAL = {"repository_url": "https://api.github.com/repos/izu-san/septone"}
HEAD = "a" * 40
BODY = f"""## Goal
Check changes
## Related work
Closes #17
Refs #15
## Verification
Tests passed
## Review
Reviewer: claude-opus-5-5
Revision: {HEAD}
No findings.
"""


class PolicyTests(unittest.TestCase):
    def check(self, body=BODY, title="ci: check PR", files=("src/main.cpp",), lookup=None):
        validate(title, body, HEAD, files, lookup or (lambda number: LOCAL))

    def test_checks_every_issue(self):
        lookup = Mock(return_value=LOCAL)
        self.check(BODY.replace("\n", "\r\n"), lookup=lookup)
        self.assertCountEqual([call.args[0] for call in lookup.call_args_list], [17, 15])

    def test_rejects_incomplete_evidence(self):
        for old, new in [
            ("Check changes", "<!-- prompt -->"),
            ("Tests passed", "  "),
            ("No findings.", ""),
            ("claude-opus-5-5", "unknown"),
            (HEAD, "b" * 40),
            ("Closes #17\nRefs #15", "See #17"),
            ("## Review", "## Verification"),
        ]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                self.check(BODY.replace(old, new))

    def test_rejects_pr_as_issue(self):
        with self.assertRaises(ValueError):
            self.check(lookup=lambda number: {**LOCAL, "pull_request": {}})

    def test_fenced_headings(self):
        self.check(BODY.replace("Tests passed", "Tests passed\n```md\n## Goal\n```"))

        self.check(BODY.replace("Tests passed", "Tests passed\n~~~md\n## Goal\n~~~~"))
        with self.assertRaises(ValueError):
            self.check(BODY.replace("Tests passed", "Tests passed\n```md"))

    def test_transferred_issue(self):
        with self.assertRaises(ValueError):
            self.check(lookup=lambda number: {"repository_url": "https://api.github.com/repos/a/b"})

    def test_self_review(self):
        body = BODY.replace("claude-opus-5-5", "self")
        self.check(body, files=["README.md"])
        for path in ["main.cpp", "docs/development/testing.md", ".github/policy.md"]:
            with self.assertRaises(ValueError):
                self.check(body, files=["README.md", path])

    def test_role_swap(self):
        body = BODY.replace("claude-opus-5-5", "gpt-5-codex")
        with self.assertRaises(ValueError):
            self.check(body)
        self.check(body.replace("No findings.", "Role swap: 2026-12-21 for this PR.\nNo findings."))

    def test_title_and_template(self):
        with self.assertRaises(ValueError):
            self.check(title="change stuff")
        template = Path(__file__).parents[1] / "pull_request_template.md"
        with self.assertRaises(ValueError):
            self.check(template.read_text())
