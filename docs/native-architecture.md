# Native implementation proposal

2026-12-21 | The project uses C++23. Library choices remain provisional. See the [client design](client-design.md) for feature scope.

## Language comparison

For long-term use on this PC, the criteria are mandatory startup work, memory management during play, integration effort for skins, audio and video, and maintainability. All candidates support ahead-of-time native compilation without application-wide garbage collection. Startup speed remains unranked.

| Candidate | Advantages for this client | Costs |
|---|---|---|
| C++23 | Direct access to C APIs such as SDL3, PipeWire, FFmpeg and Lua through headers. RAII can manage resources for an entire song together | Lifetime and cross-thread sharing errors can cause runtime failures. Lua error handling requires care around C++ destructors |
| Rust | Compile-time detection of many ownership and thread-sharing errors in chart parsing and history processing | Requires wrapper selection, FFI for uncovered native APIs and management of callback lifetimes |
| Zig | Explicit allocators and straightforward access to C APIs | More manual design of ownership and cleanup on error for large amounts of skin and database state |

**Decision** — Use C++23 with a planned Clang, CMake and Ninja toolchain. C APIs cover most major external functionality. A single language for the first personal release reduces integration maintenance. Encapsulate owned handles in dedicated types and avoid sharing mutable pointers across threads. Use ASan/UBSan during development and TSan in a separate build.

## Startup through song selection

1. Initially read only display and input settings, the last skin and the selection position. Open a window with SDL3. The Vulkan backend of SDL_GPU is a rendering candidate.
2. Query the local chart index for the visible portion of the last table first. Load only the necessary skin, images and fonts for selection. On first launch with an empty index, offer registration of song folders and tables.
3. Once input works, refresh tables, scan changed charts, load offscreen cover art and compute bot statistics. Publish only complete generations of updates. Keep full library scans, network waits and Lua execution for every screen off the sequential startup path.
4. Prepare audio during selection and unpack the chart and keysounds after confirmation. Finish decoding and device initialization before the first keypress.

From the player's perspective, startup ends when song selection works. Time individual steps only if startup feels slow. No comparative measurements of existing clients are planned.

## Processing during play

| Component | Work | How to avoid stalls |
|---|---|---|
| Input and judgments | Process presses and releases in capture timestamp order, produce judgments and sound commands | Choose a dedicated input path appropriate to the device. Keep timestamps independent of render loop iterations |
| Audio | Mix BGM and keysounds with PipeWire | Use a fixed-capacity command queue and preallocated voices. Avoid allocation, deallocation, file access, logging, lock waits and Lua execution |
| Display | Render the skin using judgment snapshots and song time | Pass state in one direction so Lua stalls and rendering delays cannot block gameplay |
| BGA | Decode ahead with FFmpeg and supply frames matching song time | Bound the queue and skip stale frames when video falls behind |
| Storage | Record finished attempts in SQLite | Keep storage off the audio thread. Identify save retries by attempt ID |

Maintain a mapping between audio playback position and the monotonic clock. Convert input timestamps to the same song timeline. Keep live input unshifted. Apply display timing only to the lane clock. Preserve recorded offsets for legacy replay playback. On input queue overflow, flag the attempt and notify the player of lost input. Increment the generation number on retry and discard previous audio commands and video. Retain old data until the audio subsystem finishes using it.

## Skin compatibility is the biggest uncertainty

Upstream 0.8.9 uses a custom LuaJ. Standard Lua alone lacks upstream functions and numeric IDs. Lua has its own garbage collector. Convert static layouts into rendering data at load time and evaluate only dynamic functions per frame on the display side. Garbage collection during dynamic evaluation can affect rendering.

- Share image, text, compositing, visibility and animation code between JSON and Lua. FreeType and HarfBuzz are candidates for text.
- The local Luxe_Flat skin is a temporary fixture. Its song selection script `load.lua` loads `main_state` and `timer_util` to control visibility and timers. The results script `resultmain.lua` accesses Gdx and Input through `luajava.bindClass`. Provide the required operations natively, following upstream `LegacySkinLuaApi`. Exclude arbitrary Java execution.
- Leave originals unchanged and report unsupported features with file and function names. Successful Lua loading alone cannot establish compatibility. Exercise selection navigation, confirmation, gameplay and results, checking value updates and input throughout. Compatibility with all skins remains unverified.

## Initial checks

1. Open the temporary skin's selection and results screens with test data. Verify input handling and changes to song titles, scores and visibility as state updates.
2. Play a single keysound and deliberately suspend display updates to verify that input and sound continue.
3. Use a small chart and known input sequence to check judgment boundaries, repeated notes on one lane, empty hits, LN endings and gauge progression. Then complete the play loop with a real song.

### Checks already performed on this PC

A temporary C++23 program compiled and ran with Clang. It linked SDL3, PipeWire, Lua, SQLite, libavcodec, FreeType and HarfBuzz together and initialized Lua and FreeType successfully. GPU rendering, audio I/O and skin execution remain untested. The system has Lua 5.5.1. Pin the version after verifying compatibility.

References include [SDL GPU](https://wiki.libsdl.org/SDL3/SDL_CreateGPUDevice), [PipeWire Streams](https://docs.pipewire.org/page_streams.html), [Lua garbage collection](https://www.lua.org/manual/5.4/manual.html#2.5) and [upstream Lua compatibility code](https://github.com/exch-bms2/beatoraja/blob/0.8.9/src/bms/player/beatoraja/skin/lua/LegacySkinLuaApi.java).
