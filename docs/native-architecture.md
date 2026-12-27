# Native architecture

Septone builds as C++23 with the [Linux Clang and Ninja preset](../CMakePresets.json). See the [build targets](../CMakeLists.txt) for dependencies and the [client design](client-design.md) for scope.

## Launch and selection

[Daily launch](specs/daily-launch.md) connects setup, saved settings and skin selection. SDL3 owns the window and event loop. The [library manager](specs/library.md) runs Python preparation in a child process for scans and table refreshes. Selection reads a local snapshot, restores the cursor and loads chart details as the player navigates.

The [preview bootstrap](../src/preview.lua) runs [embedded Lua modules](../src/preview/) in a private VM per skin. C++ selects the scene. Navigation and the sandbox initialize before configuration, layout and shared widgets. Selection and play use separate frame callbacks. Decide and both result scenes share the play callback. Skin imports only see the pass-local sandbox. The client supports a subset of beatoraja's Lua and JSON skin APIs. Text uses Fontconfig, FreeType and HarfBuzz. See [skin evaluation](specs/skin-evaluation.md) for supported operations and known differences.

As a performance goal, prepare static layouts at load time and evaluate only dynamic functions per frame. Verify interaction and rendering beyond successful Lua loading. Skin execution must leave original files unchanged, exclude arbitrary Java calls and identify unsupported calls by file and function. See the [selection sandbox](specs/selection-preview.md).

## Play

- [Session control](../src/session.cpp) verifies and decodes the selected chart, prepares samples and drives judgments from timestamped input. A separate rendering thread consumes stage state. [Timing rules](specs/audio.md) cover capture, playback and retry.
- libsndfile decodes samples. PipeWire runs the mixer on its thread loop with bounded command queues and preallocated voices. FFmpeg handles movie decoding.
- Live play requires X11 or XWayland. [Selection](../src/preview_renderer.cpp) and [Stage](../src/stage.cpp) share OpenGL ES and a [frame deadline policy](specs/frame-pacing.md). Selection owns its context on the SDL thread and releases it before stage entry. Each stage worker owns a fresh context, including Decide and both Results. If EGL binding fails or selects llvmpipe, try direct GLX ES on the same visual. Retain the EGL option on software-only servers. Initialization failure falls back to software composition. Explicit GPU capture uses EGL only and propagates errors.
- [Lane motion](decisions/0003-frame-pacing.md) uses bounded snapshot age during live manual play. The renderer never advances the simulation or reads the audio queue.
- SQLite stores [single-song attempts](specs/history.md) and [course attempts](specs/course-run.md) separately. Save retries use the frozen attempt ID.

Design constraints from the original proposal still apply. Keep live input unshifted and use the same judgment clock for [replay](specs/replay.md). Apply display offsets only to lane presentation. Flag input overflow and report lost input to the player. Bound BGA decode queues and skip stale frames. Prepare samples and initialize output before live play. Map playback position to monotonic time as specified in the [audio clock decision](decisions/0001-audio-clock.md). Rendering and Lua stalls must not block gameplay.

## Evidence and limits

The [seven-key verification report](specs/m5-verification.md) records original skin comparisons and isolated playback with simulated input, software rendering and a private PipeWire null sink. The [GPU test](../CMakeLists.txt) uses surfaceless EGL with software rendering. Follow the [testing policy](development/testing.md) for sanitizer coverage. Explicitly stall rendering and check that input and audio continue. That stress check, physical input, physical display timing, audible device output and compatibility with other skins remain outside this evidence.

## Historical language decision (2026-12-21)

For long-term use on this PC, the criteria are mandatory startup work, memory management during play, integration effort for skins, audio and video, and maintainability. All candidates support ahead-of-time native compilation without application-wide garbage collection. Startup speed remains unranked.

| Candidate | Advantages for this client | Costs |
|---|---|---|
| C++23 | Direct access to C APIs such as SDL3, PipeWire, FFmpeg and Lua through headers. RAII can manage resources for an entire song together | Lifetime and cross-thread sharing errors can cause runtime failures. Lua error handling requires care around C++ destructors |
| Rust | Compile-time detection of many ownership and thread-sharing errors in chart parsing and history processing | Requires wrapper selection, FFI for uncovered native APIs and management of callback lifetimes |
| Zig | Explicit allocators and straightforward access to C APIs | More manual design of ownership and cleanup on error for large amounts of skin and database state |

The project chose C++23 for direct C API integration and RAII. An early link probe initialized Lua and FreeType. The current build requires Lua 5.4 or later.

## Renderer change (2026-12-23)

[Gameplay frame pacing work](https://github.com/izu-san/septone/pull/113) introduced the EGL and OpenGL ES renderer for X11. This superseded the SDL_GPU Vulkan candidate.
