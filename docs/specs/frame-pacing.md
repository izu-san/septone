# Animated scene presentation

[Issue 214](https://github.com/izu-san/septone/issues/214) and [decision 3](../decisions/0003-frame-pacing.md) cover application cadence. Physical presentation remains in #114.

## Ownership

PreviewRenderer owns selection output on the SDL thread. Use skin::Gpu for the verified 1920 × 1080 skin coordinate space on X11. Use software composition for other sizes, SDL surfaces and initialization failure. Settings remain event-driven. Release the selection context before a session queries the XID. Each Stage worker owns a new renderer for Decide, Game or either Result. Join it before returning the window to selection.

Keep skin source order, hit regions, authored timers, clipping, fonts, notices and modifier-panel suppression. Add no UI. Compose a complete opaque frame before each swap. Only retain immutable sheets with stable addresses. Backend and text caches own them independently of the skin replaced on Result save. Mutable graphs, chart artwork and video require separate uploads.

Use private RenderConnection visual validation, error routing and XSync checks. Finish binding and pipeline setup before retaining sheets. On EGL failure or a Mesa llvmpipe or softpipe renderer, try direct GLX with fresh state. Preserve a working software EGL option when hardware GLX is unavailable. Record the chosen API and renderer. Successful hardware GLX is a process-local hint for the same window ID. Revalidate it and fall back to EGL on failure. Never share GL objects between scenes. Selection retries the complete frame in software on a deferred upload failure. Stage preload failure uses software, cancellation stops preparation and runtime errors follow window or stage error paths. Explicit GPU capture uses EGL only and propagates errors. Default capture uses software.

## Deadlines

FramePacer combines swap feedback, reported refresh in mHz and the optional FPS cap. Synchronized GPU windows use SwapGuard. After 100 ms idle preserve incomplete warmup and learned timer mode, restarting detection for a previously blocking driver. A changed refresh resets the guard. Preserve the existing Game policy for unknown refresh and uncapped output. Software sync and non-game scenes with unknown sync rate use timer deadlines with a 144 Hz fallback. With sync and cap both off, bound non-game animation by the reported rate or the same fallback.

SelectionWindow processes up to 512 queued events in order between selection draws. Coalesce selection redraws, stopping the batch at window handoff, editor entry, failure or quit. Use event waits for whole milliseconds and sleep for the submillisecond remainder. Skip hidden, minimized and occluded selection swaps. Preserve static settings waits. A synchronized swap may delay selection input by a refresh or more on a stalled driver. No gameplay events share that loop.

## Lane clock

Generation pairs an advancing manual song sample with the SDL pump timestamp used to acquire it. Publish both under the stage mutex. The timestamp stays outside the session handoff. Autoplay and replay use an automatic engine with variable-rate presentation segments, even at nominal speed. Exclude both from prediction.

At live frame sampling LaneClock adds the nonnegative age in microseconds, saturating at 4000 us. Never accumulate corrections. Do not predict pre-start, nonadvancing, closing or capture samples. The first nonnegative tick can advance by the same bound. Keep a per-renderer high water mark so an origin update or closing cannot reverse motion. Reset it on each generation. Apply display offset once. Preserve simulation time for skin timers, judgments, audio, input, video and replay. Never consume the audio queue from the renderer.

## Checks

Use deterministic sampling, cap, idle, retry, offset and failure tests plus the [isolated experiment](../../tests/experiments/214/README.md). Compare matched work, swap blocking, waits, snapshot ages and adjacent song steps. Report median, p95, p99, maximum and intervals over 50 ms. Investigate two such gaps in a steady scene or a transition increase above 100 ms. Include context setup in transitions and comparison reload in Result. Check restoration, retry and complete frames separately. Swap returns do not measure scanout.
