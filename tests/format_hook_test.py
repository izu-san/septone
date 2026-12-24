"""Exercise actual commits in a disposable repository."""

import os
import shutil
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
GOOD = "void f() {\n    f();\n    f();\n}\n\nvoid g() {\n}\n"


def check(repo):
    config = {key: value for key, value in os.environ.items() if not key.startswith("GIT_")}
    config.update(GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")

    def git(*args, error=None, env=config):
        result = subprocess.run(["git", *args], cwd=repo, capture_output=True, env=env)
        if error is None:
            result.check_returncode()
        else:
            assert result.returncode and error in result.stderr, result.stderr
            return result.stderr
        return result.stdout

    git("init", "-q")
    git("config", "user.name", "Test")
    git("config", "user.email", "test@example.invalid")
    git("config", "core.hooksPath", str(ROOT / ".githooks"))
    style = repo / ".clang-format"
    style.write_bytes((ROOT / style.name).read_bytes())
    lint = repo / ".clang-tidy"
    lint.write_bytes((ROOT / lint.name).read_bytes())
    source = repo / "two words.cpp"
    ignore = repo / ".clang-format-ignore"
    for bad in (
        GOOD.replace("    ", "  "),
        GOOD.replace("\n\n", "\n"),
        "void f(bool b) {\n    if (b)\n        return;\n}\n",
        "void g() {}\n",
        "// " + "x" * 98 + "\n",
        "//\tinvalid\n",
        "// NOLINT\n",
        "// NOLINTBEGIN\n",
        "// clang-format off\n",
    ):
        source.write_text(bad)
        git("add", ".clang-format", ".clang-tidy", source.name)
        ignore.write_text("*\n")
        source.write_text(GOOD)
        git("commit", "-m", "bad", error=b"two words.cpp")
        assert git("show", ":" + source.name) == bad.encode()
        assert source.read_text() == GOOD

    ignore.unlink()
    git("add", ".")
    tools = repo / "bin"
    tools.mkdir()
    for tool in ("git", "python3"):
        (tools / tool).symlink_to(shutil.which(tool))
    git("commit", "-m", "missing", error=b"clang-format", env={**config, "PATH": str(tools)})
    (tools / "clang-format").symlink_to(shutil.which("clang-format"))
    git("commit", "-m", "missing", error=b"clang-tidy", env={**config, "PATH": str(tools)})
    shutil.rmtree(tools)

    source.write_text("int *p = 0;\n")
    git("add", source.name)
    source.write_text(GOOD)
    lint.write_text("Checks: '-*,bugprone-unused-raii'\n")
    git("commit", "-m", "lint", error=b"modernize-use-nullptr")
    git("add", source.name)

    style.write_text("invalid: true")
    source.write_text("unstaged")
    git("commit", "-m", "good")
    assert source.read_text() == "unstaged"
    git("add", ".clang-format")
    git("hook", "run", "pre-merge-commit", error=b"invalid")
    git("restore", "--source=HEAD", "--staged", "--worktree", ".")
    orphan = repo / "orphan.hpp"
    orphan.write_text("#pragma once\nint *p = 0;\n")
    git("add", orphan.name)
    orphan.write_text("#pragma once\nint *p = nullptr;\n")
    git("commit", "-m", "header", error=b"modernize-use-nullptr")
    git("add", orphan.name)
    orphan.write_text("broken")
    source.write_text('#include "orphan.hpp"\n\n' + GOOD)
    git("commit", "-m", "staged header")
    git("restore", orphan.name)
    git("commit", "-m", "include", "--", source.name)
    git("rm", orphan.name)
    git("commit", "-m", "deleted header", error=b"file not found")
    git("restore", "--source=HEAD", "--staged", "--worktree", ".")
    lint.write_text("Checks: '-*,unknown-check-name'\n")
    git("commit", "-am", "unknown", error=b"unknown-check-name")
    git("restore", "--source=HEAD", "--staged", "--worktree", ".")
    lint.write_text("Checks: '-*,bugprone-unused-raii'\n")
    git("commit", "-am", "incomplete", error=b"required checks")
    git("restore", "--source=HEAD", "--staged", "--worktree", ".")
    second = repo / "second.cpp"
    source.write_text("void f() {}\n")
    second.write_text("void g() {}\n")
    git("add", ".")
    diagnostics = git("commit", "-m", "multiple", error=b"second.cpp")
    assert b"two words.cpp" in diagnostics, diagnostics
    second.write_bytes(b"// \xff\n")
    git("add", second.name)
    git("commit", "-m", "encoding", error=b"second.cpp:1")
    git("rm", "-f", second.name)
    git("restore", "--source=HEAD", "--staged", "--worktree", ".")

    second.symlink_to(source.name)
    git("add", second.name)
    git("commit", "-m", "link", error=b"non-regular")
    git("rm", "-f", second.name)
    src = repo / "src"
    src.mkdir()
    nested = src / ".clang-tidy"
    nested.write_text("Checks: '*'\n")
    git("add", ".")
    git("commit", "-m", "nested", error=b"root C++ settings")
    git("rm", "-f", "src/.clang-tidy")
    src.mkdir(exist_ok=True)
    (src / "preview.hpp.in").write_text("constexpr int value = @PREVIEW@;\n")
    lua = src / "preview.lua"
    lua.write_text("1")
    second.write_text('#include "preview.hpp"\n\nstatic_assert(value == 1);\n')
    git("add", ".")
    git("commit", "-m", "generated")
    lua.write_text("2")
    git("add", ".")
    lua.write_text("1")
    git("commit", "-m", "lua", error=b"static assertion failed")
    git("restore", "--source=HEAD", "--staged", "--worktree", ".")

    modules = src / "preview"
    modules.mkdir()
    widget = modules / "widgets.lua"
    widget.write_text("0")
    (src / "preview.hpp.in").write_text("constexpr int value = @PREVIEW@ + @preview_widgets@;\n")
    git("add", ".")
    git("commit", "-m", "module")
    widget.write_text("1")
    git("add", ".")
    widget.write_text("0")
    git("commit", "-m", "module edit", error=b"static assertion failed")
    git("restore", "--source=HEAD", "--staged", "--worktree", ".")

    # Model a commit imported from a branch without the hooks.
    source.write_text(GOOD.replace("\n\n", "\n"))
    git("add", source.name)
    tree = git("write-tree").strip().decode()
    imported = git("commit-tree", tree, "-p", "HEAD", "-m", "import").strip().decode()
    git("restore", "--source=HEAD", "--staged", "--worktree", ".")
    git("commit", "--allow-empty", "-m", "diverge")
    head = git("rev-parse", "HEAD")
    git("merge", "--no-edit", imported, error=b"two words.cpp")
    assert git("rev-parse", "HEAD") == head
    git("merge", "--abort")
    git("switch", "--detach", imported)
    git("hook", "run", "pre-commit")
    git("hook", "run", "pre-commit", "--", "--all", error=b"two words.cpp")
    git("hook", "run", "pre-commit", "--", "--al", error=b"Usage")
    git("rm", source.name)
    git("commit", "-m", "delete")


if __name__ == "__main__":
    with TemporaryDirectory() as directory:
        check(Path(directory))
