# 3. Share presentation policy and sample lane motion at render time

Proposed 2026-12-27 for [#214](../specs/frame-pacing.md).

The owner trace at 91aa078 (2560 × 1440, sync on, uncapped, BGA on, original selection and play skins) at 143.91 Hz measured median selection and Decide work of 25.92 and 67.92 ms. Gameplay returned 143.7 times per second but the median change between adjacent song steps was 1.054 ms versus 0.041 ms for frame starts.

Use a common GPU compositor and deadline policy with scene-local lifetimes. Keep SDL events on the main thread and gameplay rendering independent of audio and input. Pair each active unit-rate snapshot with its acquisition time. Sample lane motion once per live frame without mutating simulation state.

Lowering sleeps alone leaves CPU composition and sampling jitter intact. Polling input faster spends CPU and still couples display to publication. A persistent render service would require new cross-thread ownership of skin resources, window changes and retry fencing. Recreating contexts can cost time at transitions but bounds resource lifetime. The projection can lead a stalled simulation by up to 4 ms and cannot correct irregular swap delivery. Reversal requires restoring per-scene backend and deadline selection and removing the optional time anchor. No persisted formats change.
