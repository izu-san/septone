# Verification by risk

For deterministic logic, write a test first. Run it and check that it fails for the expected reason. Implement the smallest behavior that passes, then refactor and rerun the relevant suite. Start bug fixes with a reproducer. If automation is impractical, document why and give repeatable manual steps and observed results. Preserve existing behavior with characterization tests before risky refactors.

| Area | Evidence |
| --- | --- |
| Chart parsing and layout | Small valid and malformed fixtures, lane permutation invariants and repeatable randomization |
| Judgment, LN and gauge | Known input traces just inside, on and outside boundaries, repeated notes and comparison with a pinned beatoraja revision |
| Score history | Temporary database, duplicate save retries, failure recovery and reload |
| Input and audio | Simulated clock and queue tests plus device playback while rendering stalls, including overflow and retry |
| Rendering and skins | Compare reference screens and exercise navigation, visibility, values and results with the real skin |
| External image, font, video and skin loading | Require self-authored valid and malformed fixtures for each affected loader. Cover truncation, malformed fields, invalid or oversized dimensions, unsupported formats and out-of-range references. Explain inapplicable cases. Check bounded allocation and specific errors or documented fallback without partial output. Run malformed fixtures under ASan with UBSan. Real-skin checks remain separate. |

Compare upstream behavior using self-authored fixtures. Do not copy or port upstream code without verifying license compatibility. Record the origin of reference cases, including upstream revisions and relevant file paths, and verify redistribution rights before committing third-party material. Use local assets read-only. Keep private assets out of commits and review submissions. For prototypes, capture a reproducible experiment and apply test-first development to extracted logic before production use. Measure latency or throughput for performance-sensitive changes under comparable conditions. Prioritize uncovered behaviors over a global coverage percentage.

## UI regression evidence

For UI changes, provide both kinds of evidence in PR Verification.

- Use deterministic fixtures with simulated input and explicit time. Assert the intended state change and rendered values, plus the absence of duplicate controls, handlers and overlays. Cover hidden, delayed and settled states, dismissal and relevant failure and recovery paths. Check persistence on reload where applicable.
- Repeat the interaction with the original skins under [desktop isolation](../../AGENTS.md#mandatory-desktop-protection). For a standalone page, exercise the page in isolation and check any adjacent skin offering the same task. If no skin applies, record why. Inspect the combined skin and native output where present for duplicates and obstruction at the same transitions. Record layouts, inputs, timings, observations and limitations. Distinguish source inspection, state traces and visible output. If isolation cannot be verified, skip the affected check and report the gap.

## Local tooling

Keep the [staged formatting and lint checks](coding-standards.md#local-c-formatting) unchanged.
Run the following commands from the repository root under
[desktop isolation](../../AGENTS.md#mandatory-desktop-protection), including during test discovery
at build time. Adjust parallelism to fit the machine.

Build with project warnings enabled (`-Wall -Wextra`, without `-Werror`). Designated initializers
intentionally omit fields, so we exclude `-Wmissing-field-initializers`. Check the build log for
warnings.

```sh
cmake --preset linux
cmake --build --preset linux -j 10
ctest --preset linux -j 6
```

After changing compiler flags, replace the build command above with a clean build
that also compiles the three targets excluded from the default build. Do not run device probes.

```sh
cmake --build --preset linux --clean-first -j 10 --target all poll_comparison output_comparison audio_device
```

Once before opening a PR, check for defects across the compilation database with the actual
target flags. This supplements the staged checks. Keep complexity judgments in review.
When changing build flags, also run the full root configuration with
`run-clang-tidy -p build/linux -j 12`. Explain any necessary named suppression at its source.

```sh
run-clang-tidy -p build/linux -j 12 -checks='-*,bugprone-suspicious-semicolon,bugprone-unused-raii,bugprone-use-after-move'
```

For ownership, lifetime, buffer, arithmetic or external data parsing changes, run ASan with
UBSan. Undefined behavior stops the test so CTest reports it.

```sh
cmake --preset linux-asan
cmake --build --preset linux-asan -j 10
ctest --preset linux-asan -j 6
```

For changes to threads, shared state or concurrent callbacks, run TSan separately.
Run both suites for overlapping risks. Exercise affected paths, including concurrent execution.

```sh
cmake --preset linux-tsan
cmake --build --preset linux-tsan -j 10
ctest --preset linux-tsan -j 6
```

On headless Linux systems with multiple EGL vendors, select Mesa inside the isolated environment
if an unavailable vendor leaks during initialization. For example, where this manifest exists,
run `export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json` before CTest.
Keep leak detection enabled.

Report the revision, commands, environment, results, durations, suppressions and coverage gaps
in PR Verification. Repeat affected checks after fixes. Distinguish local simulation, CI and
device evidence. Keep CI at its existing checks. Only consider adding a local check to CI after
a defect it would have caught reaches main.
