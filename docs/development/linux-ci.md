# Linux CI

The Linux client workflow runs the Linux CMake presets and CTest for pull
requests targeting main. After checkout, the job compares the PR merge
tree with its first parent. Markdown-only changes skip image preparation,
build and tests even for diffs larger than 300 files. The separate Septone
PR policy still runs. If main has advanced, update the
PR branch to test the combined tree. Merging does not repeat the tests.

## Shared build image

Edit the package list or Ubuntu release in `.github/ci/Dockerfile`.
The Docker build reads only that file from stdin. It pulls the current base
and resolves packages from Ubuntu on each clean build. The resulting image
contains the toolchain, software renderer and fonts. Each PR builds the
client from scratch inside a fresh container without network access.

Actions caches the saved image by runner architecture, UTC ISO week and
Dockerfile hash. A main push changing the Dockerfile or Linux workflow and
manual runs on main populate the default-branch cache. The daily
22:17 UTC check repairs missing entries and looks three hours ahead
to seed the next week on Sunday.
A hit on main only checks for the key. PRs can restore that cache without
registry credentials. A cache written by a PR stays scoped to its merge ref.

A missing, evicted or unreadable archive triggers a local rebuild. A PR
can therefore run even if the scheduled job is delayed. No previous week
or partial key is restored. Weekly rebuilds pick up new base images and
available package updates. For an urgent refresh, change the Dockerfile
(for example, add a comment identifying the update) to invalidate all
scopes and check the installed versions in the build log. For a corrupt
entry, delete the affected key in Actions caches. Run Linux client
manually on main to repair a missing shared entry. Rerun the PR for a
PR-local entry.
Cache entries are immutable. A local fallback cannot replace a bad hit.

To measure a clean build, use a new Dockerfile hash and check the cache
miss, package installation and upload before compilation.
Rerun the same PR job and confirm a hit, image load and absence of package
installation. Compare the complete job including restore and upload,
configure, build and CTest.
