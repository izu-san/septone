# C++23 standards

Follow the [native architecture](../native-architecture.md). Keep library dependencies behind small interfaces.

- Make headers compile on their own. Include direct dependencies and keep implementation details in source files unless callers need the definition.
- Use `std::optional` for normal absence. Distinguish malformed or unreadable input with a descriptive exception such as `std::runtime_error`. Use an explicit error result where recovery is part of normal control flow. Translate failures at thread and callback boundaries.
- Reject symlinks and preserve access restrictions. Before replacing a recognized file, exclusively create a unique sibling, check writes, flush and close, then rename atomically. Remove the temporary file on failure. Follow the [data ownership rules](workflow.md). Specify any power-loss durability requirement separately.
- Keep scans, network waits, bulk decoding and unbounded database work off the interactive main loop. Continue pumping events during long jobs. Allow scheduled presentation waits.
- In project Lua, declare helpers and state with `local`, export only the intended API and keep per-frame callbacks small. Follow surrounding indentation and naming.
- Use RAII for owned resources, including C handles. Specify ownership and lifetime for borrowed data. Keep exceptions inside C++ boundaries and prevent Lua error paths from skipping required destruction.
- Separate deterministic chart, judgment and scoring logic from device access and rendering. Pass time and random state explicitly. Name clock domains and units, and centralize conversions to song time.
- Validate sizes, offsets and arithmetic before indexing or allocating from external data. Report actionable errors with source context. Preserve original charts and skins.
- Document thread ownership, synchronization, queue capacity, overflow behavior and shutdown order. Publish complete snapshots. Keep input timestamps independent of rendering.
- Preallocate audio buffers and voices. Keep callback work bounded. Exclude allocation, deallocation, blocking, file access, logging and Lua from the audio callback, including indirect calls and final reference releases.
- On retry, reject stale commands and frames by generation. Reclaim old resources off the audio thread only after consumers release them.
- Explain necessary static analysis suppressions locally.

## Size and responsibility

Keep entry points such as `run_window`, `play::run` and `Stage::draw` focused on calls and their order. Give a new feature's state, decisions and error handling to a dedicated type or function.

Use 100 physical lines per function and 500 per file as initial guides. For Lua and tests apply only the file guide. Reconsider responsibility when crossing a guide and reduce existing excess as you touch it. Before adding to an oversized function or file, extract the related code so the feature leaves it no larger than before extraction (link that baseline in the feature PR). Submit the behavior-preserving extraction in its own PR before the feature PR.

A cohesive unit may cross a guide or grow further only with a one-line explanation of its single responsibility in the PR. Revisit the numbers with experience. Keep this judgment out of hooks and CI.

## Local C++ formatting

Use clang-format 23.1.7 (provided locally by the Arch Linux clang package) with the root `.clang-format`. Indent blocks with four spaces. Separate function definitions with a blank line. The formatter also separates other definition blocks such as classes and enums. Keep LLVM continuation alignment. Use blank lines within functions to group related steps during review. Do not reformat unrelated files.

Install the hooks once per clone with Python 3 and Git 2.36 or newer available. Check `git config --get core.hooksPath` and the active hooks directory first. If you have custom hooks, chain the checks from them instead of replacing them. Otherwise run:

```sh
git config --local core.hooksPath .githooks
git hook run pre-commit -- --all
```

After staging, the commit and automatic merge hooks check whole staged C++ files against the staged configuration. A style change checks all tracked C++ files. The checks never rewrite files. Run `clang-format -i -- path/to/file.cpp` on the working copy, review the result and stage only intended edits. Run `python3 tests/format_hook_test.py` to verify the hooks in a temporary repository.

Do not bypass checks. Git can skip hooks during rebases, cherry-picks and fast-forward updates or with `--no-verify`, and branches without executable hooks have no protection. After such a checkout or history rewrite, verify the full index from the repository root with `git hook run pre-commit -- --all`. Run the full check when upgrading clang-format too.
