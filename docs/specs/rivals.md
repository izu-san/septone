# Local rival generation (#9)

Implement the [initial target algorithm](../client-design.md#initial-target-algorithm)
as a C++ service for [#10](https://github.com/izu-san/septone/issues/10).
Construct one immutable generation outside play from the regular history DB,
a priority-ordered list of table levels (each mapping SHA-256 to chart features),
a provisional percentage and named opponents with signed percentage point offsets.
Rebuild explicitly to refresh. Startup wiring, user settings UI, match selection,
pacing and outcomes belong to #10. Never write history.

Use descending insertion sequence. Read completed non-assist rows. Autoplay,
replays, withdrawals and courses never enter regular history. Exclude failed
unshifted Hard, ExHard and Hazard (the stopping gauges). Retain ordinary
end-of-song failures and loss annotations as in [history](history.md).
Each maximum is twice the sum of PG, Great, Good, Bad and Miss,
excluding Empty. Skip zero maxima. Propagate database and record errors.

Match the full history rules key for the chart. For other charts in the first
containing level use only the LN category (LN, CN, HCN or mixed), regardless
of gauge, rank or TOTAL. Represent each by its latest five eligible rates'
median. Exclude the target itself. Use midpoint medians for even counts.
For specialty weights use scratch heads and held heads divided separately
by total heads on the actual target and indexed peers, including unplayed
charts. Rescale each axis by the level minimum and maximum, including the
target. A constant or unavailable axis contributes zero. Count charge tails
only toward maximum EX. Reject invalid percentages and empty targets.

Verify temporary database reload, exclusions, independent bests, per-play
normalization, five-play and twenty-chart boundaries, sparse blending,
priority, out-of-table fallback, provisional labeling, frozen retries,
the three design examples, clamping and half-up rounding.

## Boundaries

- Use the assist key partition, independent of lamp. No holds means ordinary LN.
  Filter peers by eligibility and category, remove self, then take 20 distinct
  hashes by latest eligible sequence. Resolve local MD5 references using
  history identity before indexing. Omit unresolved rows and empty peers.
- Use the caller's resolved branch for each chart. A target is a value for
  that branch. Reuse it on retry. A branch change with a different maximum
  or features requires a new query against the same generation.
- Add base + scratch offset times scratch weight + LN offset times LN weight
  in points. Use finite offsets within ±100 and provisional rates in [0,100].
  Clamp, scale, and treat values within 1e-9 EX of a half as ties.
  Check reversed and intermediate weights and scores around 57.5.
- Read one snapshot. Construct before replacing a generation so errors leave
  existing targets available. On initial read failure the caller can continue
  play without rivals. A missing DB is empty.
