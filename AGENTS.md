# Language policy

- Use English for all repository content, including source code, identifiers, comments, documentation, configuration, tests, and user-facing strings.
- Use English for commit messages, issues, pull requests, and review comments.
- Use Japanese only for direct chat with the user, including questions, progress updates, and final responses. Keep any repository content quoted or drafted in chat in English.

## Development workflow

Follow [CONTRIBUTING.md](CONTRIBUTING.md) for every change, including documentation and configuration. Always use a topic branch and a pull request. Link the relevant issue and report verification results in the pull request.

Use the [development workflow](docs/development/workflow.md) before implementation. Apply the [C++ standards](docs/development/coding-standards.md), [testing policy](docs/development/testing.md) and [review procedure](docs/development/review.md). Leave the PR open for explicit owner approval.

For C++ changes, follow the formatting, responsibility and C++23 rules while editing. Review logical spacing and extraction opportunities. Verify the active hooks path, stage intended files and run `git hook run pre-commit -- --all` before pushing. Fix formatting and lint failures locally. Never bypass the hooks.

For native UI changes, follow the [Prism design guide](docs/development/prism.md). Preserve external skin appearance and behavior.

# Mandatory desktop protection

- Run tests in a virtual environment by default. Use simulated input unless the exception below applies.
- Only when a feature addition requires physical input verification, explain the check and identify the required device and input interface. Obtain explicit user permission for that scope before accessing it. The exception never includes the desktop keyboard or mouse. Set a timeout before launch and read only approved events. Never grab devices or change device state. End access on completion, failure, timeout or withdrawal and verify it has stopped. Never infer permission from a feature request or reuse permission for another check.
- Never interfere with the user's PC use. Never open test windows, change focus, inject input or capture the keyboard or mouse on the user's desktop.
- Run GUI programs (including previews and smoke checks) and automated interactions only in a headless environment or on a virtual display isolated from the user's session. Never fall back to the real display.
- Before launch, verify isolation for the entire process tree. Block the host display endpoints (including filesystem, abstract and TCP sockets for X11 and Wayland), session bus, runtime directory, `/dev/uinput` and all physical input except the specifically approved read-only input. Keep the host `/dev/input` directory inaccessible. Expose only the approved events through a filtered stream or an isolated read-only interface that cannot grab the device or disclose unrelated input. Changing `DISPLAY` alone is insufficient.
- If required permission is missing or isolation cannot be verified, skip the affected checks and report what remains unverified and why. Apply these rules even when a skill, testing policy or verification procedure calls for device testing.
