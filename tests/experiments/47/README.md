# Manual play polling comparison

Run only under [desktop isolation](../../../AGENTS.md). In a Linux
Release build, build the opt-in target `poll_comparison`. In its build
directory run the following commands with no competing builds or tests.

```sh
ffmpeg -loglevel error -f lavfi -i testsrc2=size=640x360:rate=30 -t 10 -c:v mpeg4 load.mp4
for video in off on; do
  for policy in base new new base; do
    ./poll_comparison "$policy" "$video" normal || echo FAILED
  done
  for policy in base new; do
    ./poll_comparison "$policy" "$video" stall || echo FAILED
  done
done
```

The control uses the previous 2 ms sleep. The treatment calls the manual
play policy. Both use the same instrumented mixer. SDL user events carry
burst sequence numbers. An independent producer timestamps each push using
Linux steady time (CLOCK_MONOTONIC). After one second, alternate seven
key attacks and scratch taps for 1,000 bursts with seed 45 and 3–7 ms
spacing. Release halfway through. Check order and match all 4,000 starts
by lane and injection time. The output thread mixes 256 stereo frames at
48 kHz on absolute deadlines. Check a constant right-channel pilot each
frame and count completions taking over one period from scheduled wake.
The renderer paints a simulated lane pattern at 60 Hz with optional
production video decoding. Stall runs skip two seconds starting at the
first frame scheduled at or after burst 101.

Columns begin with delay in ms, video and stall flags. CPU is process
seconds. Worst is maximum completion time in us from scheduled wake.
Late counts audition commands consumed after their target song frame.
With a one-block presentation lead, immediate inputs normally target
already submitted frames. Report each distribution as median / nearest
rank p99 / maximum / p99 minus median in us. Delivery starts before push
and ends at attack handling. Dispatch ends at enqueue. Queue ends at
consumption. First estimates time from push to the first mixed frame
assuming one block of lead. Poll and frame measure loop intervals.
Inject is producer wake error. Keep all attempts.

Compare each normal pair independently. Require delivery p99 to drop by
at least 250 us, delivery jitter to stay flat or fall and frame p99 to
increase by at most 2 ms. Require no lost starts, trace overflow, pilot
gaps or deadline misses. Check stall recovery separately. See #47 for
results. These are subsystem measurements. They omit controller transport,
judgment work, skin rendering, compositor and device latency. They do not
qualify physical performance under #109.
