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

Give each function one responsibility. Name operations and values so readers can follow the code without comments. Use early returns for guards. Extract complex conditions into named predicates or local constants. Separate logical steps with one blank line. Use comments to explain constraints and decisions.

Review a function for extraction above 50 physical lines or three nested control structures. Count nested conditionals, loops, switches and exception handlers. Count an else-if chain at one level. Use 500 physical lines per file as an initial guide. For Lua and tests apply only the file guide. Reconsider responsibility when crossing a guide and reduce existing excess as you touch it. Before adding to an oversized function or file, extract the related code so the feature leaves it no larger than before extraction (link that baseline in the feature PR). Submit the behavior-preserving extraction in its own PR before the feature PR.

A cohesive unit may cross a guide or grow further only with a one-line explanation of its single responsibility in the PR. Revisit the numbers with experience. Keep this judgment out of hooks and CI.

## Choosing C++23 facilities

- Prefer `const` for values that stay fixed and `constexpr` for compile-time constants. Name domain values such as lane indices, units and protocol limits. Keep obvious arithmetic literals local.
- Use RAII and value types first. Prefer `std::unique_ptr` for exclusive dynamic ownership. Use `std::shared_ptr` only for shared lifetime. Borrow contiguous data through `std::span` and text through `std::string_view` when the lifetime and termination requirements allow it. Own data crossing an asynchronous boundary unless a longer lifetime is guaranteed.
- Prefer `std::expected<T, E>` for recoverable failures. Use `[[nodiscard]]` when ignoring a result risks losing an error or a required value. Preserve the exception boundaries above.
- Prefer `std::chrono` for clocks and durations. Keep named integer units at chart, device and skin boundaries with explicit conversions and rounding.
- Use `std::ranges` algorithms when they express the operation clearly. Keep explicit loops when order, bounded work or lifetime is clearer. The real-time constraints above apply to every abstraction.

## Local C++ formatting

Use clang-format and clang-tidy 23.1.7. Follow the root configurations. Use four spaces for indentation, no tabs, at most 100 characters per line, attached K&R braces and braces even for single-statement conditionals and loops. Use four spaces for continuation indentation with LLVM alignment. Leave namespace contents unindented. Write pointers and references as `T *value` and `T &value`. Write function definitions on multiple lines, including empty bodies. Short lambdas may stay inline. Separate definitions with one blank line and never stack blank lines. Review logical spacing by hand.

Install the hooks once per clone with Git 2.36+, Python 3, pkg-config, both LLVM tools and the Linux build dependencies available. Check `git config --show-origin --get core.hooksPath` and the active hooks directory first. Chain existing custom hooks instead of replacing them. Otherwise run from the repository root:

```sh
git config --local core.hooksPath .githooks
git hook run pre-commit -- --all
```

Normal commits and automatic merge commits check formatting and lint on entire staged C++ files. Header, configuration, hook or preview generator input changes trigger a full check. The checker reads the index into a temporary tree and leaves both staged and unstaged edits untouched. It treats each header as a standalone translation unit. The Linux syntax check uses explicit C++23 flags and dependency headers, with test fixture definitions available to tests. It cannot verify inactive preprocessor branches or replace a build with the actual target flags. Keep these inputs in sync with CMake.

Run `clang-format -i -- path/to/file.cpp` on the working copy. Inspect brace placement, macros, comments and conditional compilation. Review each lint finding and fix its cause. Explain any necessary named suppression locally. Stage only intended edits and run `git hook run pre-commit`. Do not bypass the hooks. Rebases, cherry-picks, fast-forward updates, branches missing the hooks and explicit bypasses can skip checks. Run the full check above before pushing and after tool upgrades. Verify hook behavior with `python3 tests/format_hook_test.py` in isolation.
