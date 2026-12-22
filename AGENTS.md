# Language policy

- Use English for all repository content, including source code, identifiers, comments, documentation, configuration, tests, and user-facing strings.
- Use English for commit messages, issues, pull requests, and review comments.
- Use Japanese only for direct chat with the user, including questions, progress updates, and final responses. Keep any repository content quoted or drafted in chat in English.

## Development workflow

Follow [CONTRIBUTING.md](CONTRIBUTING.md) for every change, including documentation and configuration. Always use a topic branch and a pull request. Link the relevant issue and report verification results in the pull request.

Use the [development workflow](docs/development/workflow.md) before implementation. Apply the [C++ standards](docs/development/coding-standards.md), [testing policy](docs/development/testing.md) and [review procedure](docs/development/review.md). Leave the PR open for explicit owner approval.

For native UI changes, follow the [Prism design guide](docs/development/prism.md). Preserve external skin appearance and behavior.

# Mandatory desktop protection

- Never run tests that interfere with the user's use of their PC. Never open test windows, change focus, inject input or capture the keyboard or mouse on the user's desktop.
- Run GUI programs (including previews and smoke checks) and automated interactions only in a headless environment or on a virtual display isolated from the user's session. Before launch, verify that the test and all child processes cannot access the user's desktop or physical input devices. Never fall back to the real display.
- Verify that only isolated display endpoints are reachable. Block access to the host X11 and Wayland sockets, session bus, runtime directory, `/dev/input` and `/dev/uinput` for the entire process tree. Changing `DISPLAY` alone is insufficient.
- If isolation cannot be verified, skip the affected checks and report what remains unverified and why. Apply this rule even when a skill, testing policy or verification procedure calls for device testing.
