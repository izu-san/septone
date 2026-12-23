# Seven-key chart events (#68)

Supersedes the event exclusions in play and bmson. Compare beatoraja
e58f5f889784d3efd5891bb98b1e1615f5faed30 with paired self-authored
fixtures in tests/reference and separate decoder, gauge, sound and position checks.

* Decode text D1–D6/D8/D9 damage in base 36 with optional WAV00,
  hidden 3x WAV assignments and SCROLLxx on SC. Decode bmson mine_channels,
  key_channels and scroll_events. Use existing lane and time limits. Reject
  invalid lanes, nonpositive or excessive damage (>1295), unsupported rates
  (outside 0..100), missing scroll definitions, duplicate lane events of the
  same kind and mines overlapping playable objects including hold bodies.
  Report missing samples through audio diagnostics. Support static placement
  including scratch shuffle. Dynamic placement maps hidden notes and mines with their row.
* Preserve song times. At one position bind objects and scroll before BPM
  then STOP at the new BPM. Last scroll wins. Integrate the outgoing visual
  rate separately from musical distance, freezing during STOP. Constant
  uses starting BPM and rate throughout. Remove mines before play with
  assist bit 64. Both modifiers affect eligibility only on actual change.
* Show mines until crossing. Sample aggregate lane pressure at crossing
  (including same-time down, excluding same-time release). Subtract raw
  damage once from every live gauge with normal floors and failure rules,
  play the sample, leave judgments, EX, combo and TOTAL counts alone.
  Test tap, hold, release, untouched, removal, failure and fresh attempts.
* On an unmatched down outside active holds use the latest strictly earlier
  hidden or visible head, visible winning ties. A mine suppresses playback.
  Fall back to the first visible object. A judged press takes its own layers.
  Test boundary times, mixed samples and retry isolation. No JVM dependency.

Crossings commit through the existing 20 ms watermark or strictly before
the next input. Late edges use existing loss reporting and clamping. At a
timestamp apply ordered inputs and their sustain updates, then silent
deadlines/sustain, then mines in lane order until stopped. Compare frame
steps and document the difference from reference frame sampling and
advancePassing before processKeyEvent. Fresh attempts start released with
no queued audio. Empty POOR is a matched candidate. Mines participate as
visible heads (including fallback) and silence only when selected. Removal
excludes them from lookup. Hold collision includes both endpoints.
Text 00 is a rest. Fractional positive bmson damage is allowed.
Reject means fail playback with a diagnostic, including unsupported extra
lanes and separate SPEED/SP extensions. Constant (bit 2) removes STOP freezes,
retains even zero starting rate and marks assist for effective BPM or rate
changes or a freeze. Record comparison results and unsupported cases by
subsystem in tests/reference/README.md.

Include the last remaining mine in the five-second finish margin. Only
survival failure can end an attempt before that crossing. Validate before
placement, including when removal is requested. Dynamic layouts skip
removed mines before permutation. WAV and SCROLL IDs use the active base.
