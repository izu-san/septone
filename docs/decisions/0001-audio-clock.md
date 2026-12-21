# Playback clock for the Linux probe

2026-12-21, implemented for [#5](https://github.com/izu-san/septone/issues/5).

The [native design](../native-architecture.md) requires captured input to survive rendering stalls and audio work to remain bounded. A frame counter in the display loop stops during the stall. A free-running start timestamp misses changes in device buffering.

Use the PipeWire stream's timing report and the count of submitted stereo frames to estimate the monotonic origin of the song. Publish one integer origin per callback. Convert SDL timestamps on the input thread. Keep chart lookup and ownership there, passing only indices and frame targets into a fixed queue. Keep the chart alive until stream shutdown. The [probe](../specs/audio.md) checks the estimate against known frame positions and a live stream. The estimate depends on the driver's reported latency and cannot measure acoustic delay.

Changing backends requires replacing the stream adapter and repeating device checks. The mixer, input mapping and chart timing remain device independent.
