# Single-song score history (#8)

Extend [play](play.md) and [record keeping](../client-design.md). On transition to Result only, freeze one random 128-bit attempt ID, UTC finish seconds, SHA-256 of local chart bytes (verify the selected MD5 or SHA-256 before parsing the same buffer, refuse stale rows with a selection warning), effective [live chart rules](live-chart-rules.md) (gauge, auto-shift, assist partition, rank and TOTAL), placement seed, layout mode, lane permutation where applicable, loss flag, EX, counts, BP and lamp. Key 5 draws again. Key 7 keeps a standard placement.

Use a separate XDG data SQLite database (fallback HOME/.local/share, septone/history.sqlite3) on main outside gameplay. Append transactionally, unique ID, identical retries succeed, conflicting reuse fails. Derive summaries directly from attempts by insertion order per chart and rules. Store maximum combo, early and late counts and elapsed seconds directly in every attempt, with zero for empty results. Include timing in duplicate checks. Reject earlier databases without migration. Both score and course writers use BEGIN IMMEDIATE before checking the schema. Require zero application_id and user_version and either no objects or the exact current table and index definitions for that database. Initialize only empty databases. Never replace an unrecognized file. Never reset after failure. Show save errors on Result. Pending memory is released on leaving. The database write remains idempotent.

Result shows current and preceding saved plays. Show the previous play, highest EX, lowest BP and strongest lamp independently with UTC dates and layouts. Earliest wins ties. Missing files or read errors are unavailable, empty history is Unplayed, zero is real.

Check temporary DB reopen, retry, conflicts, write failure and recovery, distinct plays winning each record, chart isolation, unplayed vs zero, grades and display text. Exercise real table charts and skins read-only with isolated history.

Keep stored lamp IDs 0 through 8. ID 9 is AssistEasy, ordered between Failed and LightAssistEasy. Save all finished attempts locally and mark loss. Only unassisted records compete. See [placement and eligibility](compatibility.md#seven-key-placement-and-eligibility-70). Sequence determines ties and previous, independent of clock. On first successful insert use the preceding sequence prefix even for later retries. Refresh on navigation and return, hashing at most the chart loader limit. Ignore relative XDG paths. Use FULL synchronous writes and atomic schema creation only on empty databases. Open, schema, corruption or lock errors must not reset history or prevent play. Test held lock recovery, invalid databases and stale digests.

For offscreen checks in an isolated environment, follow [play](play.md) and set SEPTONE_PLAY_DIGEST to the chart row digest. Stage.LocalPlayback confirms a temporary table row through the unmodified selection skin, runs the attempt with no presses, saves twice, reopens a temporary history and renders record lines. Run the History tests for deterministic failure cases.

## Compare scoring conditions (#36)

Non-default gauge and shift pairs have their own comparison keys. Standard Normal LN keeps its original key. A survival failure that reaches Result is saved. As in BMSPlayer.STATE_FAILED, holding just START or SELECT during failure close goes directly to a new attempt without entering Result. These interrupted attempts do not produce a completed Result record.

Previous and best records use only completed attempts (including Failed) with equal chart hash and conditions, ordered by the explicit seq primary key. Layout, seed and loss remain annotations. Branches with identical effective conditions share records even if note counts differ.

The history reader uses the latest completed rule group. Selection uses the latest competitive group. An invalid latest key makes history unavailable.

Verify mixed conditions, including a newer incomplete row. Repeat with BMS and bmson using both MD5 and SHA-256 table rows.
