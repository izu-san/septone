# Development workflow

Write repository content, commits, issues, pull requests and reviews in English.

## Plan the work

Choose an [issue](https://github.com/izu-san/septone/issues) or open one with a goal and observable acceptance criteria. Assign roadmap work to the relevant [milestone](https://github.com/izu-san/septone/milestones). Track progress through issues so a pull request and its issue count as one task. Close each milestone after verifying its end-to-end goal.

Follow the [development workflow](docs/development/workflow.md) to specify behavior and choose a verification strategy. Use the [C++ standards](docs/development/coding-standards.md) and [testing policy](docs/development/testing.md) during implementation.

## Make a change

[Enable local formatting and lint checks](docs/development/coding-standards.md#local-c-formatting) before editing C++ files.

1. Branch from an up-to-date `main`. Use a short lowercase kebab-case name such as `feat/2-skin-loader`. Include the issue number when available.
2. Use one of `feat`, `fix`, `refactor`, `perf`, `docs`, `test`, `chore` or `ci` as the branch prefix and Conventional Commit type. For example, use `feat: load the song selection skin` for the pull request title.
3. Open a pull request against `main` for every change, including typo fixes. Record the checks performed and any remaining gaps. Use `Refs #2` for partial work. Use `Closes #2` in the description when the change completes the issue so GitHub closes it on merge.
4. Review the diff and resolve all review threads. Keep `main` buildable and playable as those capabilities become available. Complete the [review procedure](docs/development/review.md) and leave the PR open. GitHub does not require a formal reviewer approval for solo work.
5. Only after the owner explicitly authorizes the reviewed revision in chat, squash merge using the pull request title. GitHub deletes the merged branch automatically.

Direct pushes, force pushes and deletion of `main` are blocked for everyone. There are no bypass actors. Require the working `Septone PR policy` check on main. See the [PR body format](docs/development/review.md#github-check).
