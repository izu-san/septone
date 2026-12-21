# C++23 standards

Follow the [native architecture](../native-architecture.md). Keep provisional library choices replaceable behind small interfaces.

- Use RAII for owned resources, including C handles. Specify ownership and lifetime for borrowed data. Keep exceptions inside C++ boundaries and prevent Lua error paths from skipping required destruction.
- Separate deterministic chart, judgment and scoring logic from device access and rendering. Pass time and random state explicitly. Name clock domains and units, and centralize conversions to song time.
- Validate sizes, offsets and arithmetic before indexing or allocating from external data. Report actionable errors with source context. Preserve original charts and skins.
- Document thread ownership, synchronization, queue capacity, overflow behavior and shutdown order. Publish complete snapshots. Keep input timestamps independent of rendering.
- Preallocate audio buffers and voices. Keep callback work bounded. Exclude allocation, deallocation, blocking, file access, logging and Lua from the audio callback, including indirect calls and final reference releases.
- On retry, reject stale commands and frames by generation. Reclaim old resources off the audio thread only after consumers release them.
- Use project clang-format and clang-tidy settings once available. Keep formatting scoped to the change. Explain necessary suppressions locally.
