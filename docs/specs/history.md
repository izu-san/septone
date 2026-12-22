# Single-song score history (#8)

Extend [play](play.md) and [record keeping](../client-design.md). On transition to Result only, freeze one random 128-bit attempt ID, UTC finish seconds, SHA-256 of local chart bytes (verify the selected MD5 or SHA-256 before parsing the same buffer, refuse stale rows with a selection warning), effective [live chart rules](live-chart-rules.md) (Normal gauge and ordinary LN with effective rank and TOTAL), chart seed, mode and actual permutation, loss flag, completed status, EX, six judgment counts, BP (Bad + Miss + Empty), final lamp. Include finished failures and flagged plays. Exclude interrupted plays, courses and future opponents. R/N start distinct plays with the same chart branch. N rerolls only the RANDOM lane mapping.

Use a separate XDG data SQLite database (fallback HOME/.local/share, septone/history.sqlite3) on main outside gameplay. Append transactionally, unique ID, identical retries succeed, conflicting reuse fails. Derive summaries directly from attempts by insertion order per chart and rules. No cached summaries or schema upgrades (reject unknown schema versions). Never reset after failure. Show save error and allow the save recovery binding (default 0) to retry unchanged on Result. Leaving discards pending memory.

Result shows current, preceding saved play and independent pre-save records (exclude own row on retry). In table selection, H toggles history for local charts. Up and Down move between rows. Show the previous play, highest EX, lowest BP and strongest lamp independently with UTC dates and layouts. Earliest wins ties. Missing files or read errors are unavailable, empty history is Unplayed, zero is real.

Check temporary DB reopen, retry, conflicts, write failure and recovery, distinct plays winning each record, chart isolation, unplayed vs zero, grades and display text. Exercise real table charts and skins read-only with isolated history.

Use scoring.md lamp order (Failed=0 through Max=8) and judgment grades, no letter ranks. All finished attempts are eligible, mark loss on records. Sequence determines ties and previous, independent of clock. On first successful insert use the preceding sequence prefix even for later retries. Refresh on navigation and return, hashing at most the chart loader limit. Ignore relative XDG paths. Use FULL synchronous writes and atomic schema creation only on empty databases. Open, schema, corruption or lock errors must not reset history or prevent play. Test held lock recovery, invalid databases and stale digests.

For offscreen checks in an isolated environment, follow [play](play.md) and set SEPTONE_PLAY_DIGEST to the chart row digest. Stage.LocalPlayback confirms a temporary table row through the unmodified selection skin, runs the attempt with no presses, saves twice, reopens a temporary history and renders record lines. Run the History tests for deterministic failure cases.

## Compare scoring conditions (#36)

Keep schema 1. Use the [effective conditions](live-chart-rules.md) as the comparison key without a score version. Normal gauge has no shift and no active bottom option. Show Normal, ordinary LN, rank and TOTAL in selection and results. Additional gauge choices belong to #41. No compatibility, migration or recovery tooling for previous development builds.

Previous and best records use only completed attempts (including Failed) with equal chart hash and conditions, ordered by the explicit seq primary key. Layout, seed and loss remain annotations. Branches with identical effective conditions share records even if note counts differ.

Selection uses the conditions of the last completed attempt by sequence. An invalid latest key makes history unavailable. Left and Right have no history action. Right still cycles layouts on confirmation.

Verify mixed conditions, including a newer incomplete row. In the isolated selection check, seed a different condition before the latest result. With H open, send Left and Right and verify the same records remain visible without navigation hints. Repeat with BMS and bmson using both MD5 and SHA-256 table rows.
