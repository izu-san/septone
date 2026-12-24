# Selection preview

For #2, validate unmodified Luxe_Flat music_select.luaskin with trusted local data. Reference beatoraja 0.8.9 SkinProperty.java (title 10/12, folder/song 1/2). Use [daily launch](daily-launch.md) without arguments. With --skin ENTRY load text Lua on the SDL main thread, resolve local modules and legacy skin/<folder>/ paths inside the canonical entry directory. Expose restricted libraries, read-only files, virtualize log writes and keep all caches in process memory. No disk writes by the skin. Trusted scripts only, no hostile resource isolation.

Show a preview using skin PNGs, settled layout coordinates, songlist rows and title destinations with [shared skin text](skin-text.md). Up/Down wrap across two sample songs and a folder. Refresh title and visibility including signed op and draw callbacks on selection changes. Limited main_state and utility support. Exclude full fidelity, custom events, animation, audio, results and real chart data (#3). Fail startup for broken entry or missing required selection layout. Diagnose unsupported API calls with script file and function even inside pcall. Skip unsupported optional content.

Verify with original synthetic fixtures (navigation, title, visibility, diagnostics, invalid input and containment), SDL dummy and sanitizers. Load local Luxe_Flat, compare selection states, image and title placement and tree hashes before/after. Keep assets private.

## Preview contract

Use standard Lua 5.4 or 5.5 with a separate environment for trusted, stationary trees. Expose basic assertions, iteration, conversion, protected calls, math, string, table and UTF-8 operations. No native module loading, OS access or arbitrary code loaders. Only require (dots as directories), dofile and io.open read regular files. Strip the matching root basename in legacy paths. Reject absolute paths, traversal and canonical escapes, including PNG wildcard results. The w mode discards log output. Reject other write modes. Diagnose unsupported calls before raising a catchable Lua error. A failed draw hides that destination.

Use the first property choice and the first lexical PNG for a trailing wildcard. Require type 5, positive canvas dimensions, a centered song list and a title destination. Use last specified x, y, w and h in pixels from bottom left. Evaluate visibility initially and after each arrow press. Positive options must hold and negative options must be false. Option 1 selects folders and 2 selects songs. Unknown options are false, unknown text is empty and preview numbers are zero. Titles have no subtitle. Start on the first song. Compare sorted SHA-256 manifests of all regular files before and after real-skin checks.

Set `SEPTONE_LUXE_FLAT` to the absolute entry file path before running CTest to include the local integration test. Without it the test skips.

After validating the layout, hide destinations with a final alpha of zero. Use the last specified alpha even for loops. Only absent timers, 0 and song bar change (11) are active, including on startup. Function timers stay inactive.
