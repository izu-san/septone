# Verification by risk

For deterministic logic, write a test first. Run it and check that it fails for the expected reason. Implement the smallest behavior that passes, then refactor and rerun the relevant suite. Start bug fixes with a reproducer. If automation is impractical, document why and give repeatable manual steps and observed results. Preserve existing behavior with characterization tests before risky refactors.

| Area | Evidence |
| --- | --- |
| Chart parsing and layout | Small valid and malformed fixtures, lane permutation invariants and repeatable randomization |
| Judgment, LN and gauge | Known input traces just inside, on and outside boundaries, repeated notes and comparison with a pinned beatoraja revision |
| Score history | Temporary database, duplicate save retries, failure recovery and reload |
| Input and audio | Simulated clock and queue tests plus device playback while rendering stalls, including overflow and retry |
| Rendering and skins | Compare reference screens and exercise navigation, visibility, values and results with the real skin |

Compare upstream behavior using self-authored fixtures. Do not copy or port upstream code without verifying license compatibility. Record the origin of reference cases, including upstream revisions and relevant file paths, and verify redistribution rights before committing third-party material. Use local assets read-only. Keep private assets out of commits and review submissions. For prototypes, capture a reproducible experiment and apply test-first development to extracted logic before production use. Measure latency or throughput for performance-sensitive changes under comparable conditions. Prioritize uncovered behaviors over a global coverage percentage.

## UI regression evidence

For UI changes, provide both kinds of evidence in PR Verification.

- Use deterministic fixtures with simulated input and explicit time. Assert the intended state change and rendered values, plus the absence of duplicate controls, handlers and overlays. Cover hidden, delayed and settled states, dismissal and relevant failure and recovery paths. Check persistence on reload where applicable.
- Repeat the interaction with the original skins under [desktop isolation](../../AGENTS.md#mandatory-desktop-protection). For a standalone page, exercise the page in isolation and check any adjacent skin offering the same task. If no skin applies, record why. Inspect the combined skin and native output where present for duplicates and obstruction at the same transitions. Record layouts, inputs, timings, observations and limitations. Distinguish source inspection, state traces and visible output. If isolation cannot be verified, skip the affected check and report the gap.

## Local tooling

Follow the [local formatting and lint procedure](coding-standards.md#local-c-formatting). Both checks run at commit time. Keep the judgment of responsibility and logical grouping in review.

- Run `cmake --preset linux`, `cmake --build --preset linux` and `ctest --preset linux` in isolation. Verify build-specific diagnostics with `run-clang-tidy -p build/linux` when changing build flags.
- Run ASan with UBSan for memory and undefined behavior checks and use a separate TSan build for concurrency. Exercise affected paths under the relevant sanitizers.
- Report commands, environment, outcomes and gaps in the PR. Distinguish CI results from device checks. Do not claim a manual check passed based on a simulated test.
