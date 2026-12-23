# Live heap by allocation stack

Follow-up to the [RSS experiment](README.md), 2026-12-23. The question
is whether a new set of live allocations accumulates after each play.
A large live allocation can be intentional. In particular, the renderer
and selection skin survive play.

## Reproduction

Use the same disposable base, isolation, timeout, data, fixed banks,
simulated input and AS16 build as in the [protocol](README.md#protocol).
Keep leak detection on and the Swap block enabled. Use Clang 23 ASan
on Linux x86-64 with symbolization. After applying the probe, make the
following additions in the disposable tree only.

1. Include `<sanitizer/common_interface_defs.h>` in `src/sample.hpp`.
2. In `src/window.cpp`, immediately after `samples = 0;` at the end of
   each seven-reading group, call
   `__sanitizer_print_memory_profile(100, 100000);`.
3. In `src/session.cpp`, immediately after `sample("result", generation);`
   inside the retry sampling loop, make the same call under `if (i == 6)`.
4. For a second build only, declare public `void collectProfile();` in
   Selection and define it before Selection::resume in selection.cpp.
   Call `skin->collectProfile();` just before the profile in window.cpp.

```cpp
void Selection::collectProfile() { lua_gc(script->vm.get(), LUA_GCCOLLECT); }
```

Use MODE=m for 16 returns (A once, B twice), n for 16 B reloads, r for
16 B attempts. With forced collection use m for 12 returns (A once,
B twice). Include s for each chart and build. For equal profile counts
use COUNT=16 or 12 for s. The measured idle processes had higher
limits (A/B 120/100 and 85/75 with collection). Once sufficient
profiles were available, SIGTERM to just the isolated client via pidfd
allowed SDL to quit normally after 19 and 13 complete profiles respectively.
Use the first 17 and 13 for matched comparisons. Match by group count,
not elapsed time. Profile printing itself pauses the client. The separate
RSS experiment supplies elapsed controls. Do not infer latency or RSS
trends from these runs, which also experienced paging.

### Reading the profiles

Keep stderr private. For each `Live Heap Allocations` header sum the
following context rows of the form `N byte(s) ... in M allocation(s)`.
Require exact equality to both live bytes and chunks in the header.
Exclude quarantine. A context is the ordered sequence of frame addresses
in one process. Do not compare addresses across processes. For Lua, sum
contexts with frame #1 in liblua.so.5.5. For client sites inspect the
first project source location and its callers. Compare selection with
selection and Result with Result. The profile is a single census after
the seventh reading, not a median. In the collection build it follows
GC, so the preceding MEM line still describes the pre-GC heap.

## Results

Each number is in bytes except the chunk count. The step is the change
outside Lua from block zero to one. Spans are maximum minus minimum
over blocks 1–16 (1–12 with GC), or Results 1–16. Net is last minus
first within that range. To catch offsetting changes, for each snapshot
from index 2 on, subtract the byte counts of index 2 by exact stack,
treating missing stacks as zero. Sum only positive differences, then
report the largest such sum. Starting at 2 avoids counting the move
from startup to reload allocation sites. All columns except Lua span
exclude the Lua group.

| Run | Step | Lua span | Other span | Chunk span | Peak positive sum | Net |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| B GC returns 1 | 2804679 | 0 | 566 | 7 | 356 | 566 |
| B GC returns 2 | 2804679 | 0 | 446 | 6 | 356 | 446 |
| B GC idle | 558 | 0 | 1044 | 16 | 508 | 90 |
| A GC returns 1 | 2664929 | 0 | 356 | 6 | 356 | 236 |
| A GC idle | 558 | 0 | 1164 | 17 | 370 | -426 |
| B returns 1 | 2804799 | 4613028 | 446 | 6 | 356 | 446 |
| B returns 2 | 2804559 | 4799660 | 686 | 7 | 476 | 686 |
| B reload | 1064 | 5267518 | 330 | 1 | 370 | 210 |
| B Results | – | 3484350 | 8082 | 170 | 648 | 1322 |
| B idle | 120 | 4756229 | 768 | 9 | 808 | 528 |
| A returns 1 | 2664719 | 4742330 | 686 | 7 | 476 | 686 |
| A idle | 0 | 4692383 | 1074 | 17 | 808 | 390 |

All 12 profile processes exited zero with no sanitizer diagnostic.
All 189 profiles reconciled exactly, including the four surplus idle
profiles and both selection endpoints in the retry process. All 100
plays (84 returns plus 16 attempts) logged non-silent blocks to the
virtual sink. A one-return pilot outside these totals also exited zero.


### What remains live

- **System sounds.** The first selection profile had 50001472 bytes
  (11 allocations) at `audio::decode` through `Sounds::load`
  (audio.cpp:48,367). On the separate return runs after the first play, 2113744 additional bytes
  came from the startup bank alongside a full new bank. Later profiles
  show the same 52115216 bytes in 12 allocations, now from the reload
  site. This fits `Sounds::replace` moving a still-playing transition
  into one of three tail slots (sounds.hpp:36). The mixer resets the
  voice at end of playback. The buffer can stay until replacement.
  The data do not identify the exact cue.
- **Selection graphics.** Two added pixel buffers (540000 and 256
  bytes) from `skin::Sheet::Sheet` (sprite.cpp:156) trace to
  `PreviewRenderer::present` (preview_renderer.cpp:94), which caches
  sheets by path. With B the two vectors at `Selection::Script::emit`
  (selection.cpp:177) also went from 139264 to 278528 bytes total.
  Selection clears and swaps the pending and displayed element vectors,
  retaining capacity. The same site stayed at 139264 on A.
- **Retry.** B's Result held 581175624 bytes of decoded song PCM at
  `audio::prepare` (audio.cpp:97), distinct from the system bank.
  All 16 Results had 631177096 bytes at the PCM decode site. Back
  on selection only the original 50001472-byte system bank size
  remained and the song allocation stack was absent. The extra
  transition buffer seen after ordinary returns was absent here.
  Transition activity at replacement can depend on timing, including
  the extra Result waits. We did not log the active cue, so the
  difference remains unexplained.

Together the PCM, sheet and element vector changes account for over
99% of the first non-Lua step in the return runs. The remaining net
10719–11535 bytes and small later differences are not fully attributed.

Lua live bytes at Results 1–16 were 6266845, 6425013, 6162747,
7819497, 9057933, 7988457, 8905199, 8646801, 7803145, 5573583,
6171651, 6031931, 5872239, 6032387, 6607301 and 6148839. The net
decrease of 118006 bytes does not exclude reachable growth. The GC
control covers selection only. **Lua retention across retries remains
unresolved** because these snapshots include uncollected garbage.

### Implication for #48

The multi-MiB fluctuations are concentrated in Lua allocations. Full
collection at each checkpoint removed that variation on the fixed
selection screen. This is a diagnostic intervention and can change
execution timing. Do not add collection to the frame loop on this
evidence.

The first-return step has identifiable owners. We did not observe a
comparable staircase of live heap bytes on subsequent returns. This
weakens the hypothesis of a growing client heap leak as the explanation
starting at the first return. The profiles end at 16 returns (12 with
GC), before the [late RSS window](README.md#interpretation) at 17–32.
They cannot exclude a later onset or attribute the resident pages. In particular, the profiles exclude
quarantine, allocator slack, direct mappings and server memory.
Equal totals at one stack can hide object turnover, and ASan can
change allocation behavior. Check more charts and longer sessions
before extrapolating to sustained play.
