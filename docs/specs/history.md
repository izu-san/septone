# Single-song score history (#8)

Extend [play](play.md) and [record keeping](../client-design.md). On transition to Result only, freeze one random 128-bit attempt ID, UTC finish seconds, SHA-256 of local chart bytes (verify the selected MD5 or SHA-256 before parsing the same buffer, refuse stale rows with a selection warning), effective [live chart rules](live-chart-rules.md) (gauge, auto-shift, assist partition, rank and TOTAL), placement seed, layout mode, lane permutation where applicable, loss flag, EX, counts, BP and lamp. Key 5 draws again. Key 7 keeps a standard placement.

Use a separate XDG data SQLite database (fallback HOME/.local/share, septone/history.sqlite3) on main outside gameplay. Append transactionally, unique ID, identical retries succeed, conflicting reuse fails. Derive summaries directly from attempts by insertion order per chart and rules. Store maximum combo, early and late counts and elapsed seconds directly in every attempt, with zero for empty results. Include timing in duplicate checks. Reject earlier databases without migration. Both score and course writers use BEGIN IMMEDIATE before checking the schema. Require zero application_id and user_version and either no objects or the exact current table and index definitions for that database. Initialize only empty databases. Never replace an unrecognized file. Never reset after failure. Show save errors on Result. The database write remains idempotent.

Result shows current and preceding saved plays. Show the previous play, highest EX, lowest BP and strongest lamp independently with UTC dates and layouts. Earliest wins ties. Missing files or read errors are unavailable, empty history is Unplayed, zero is real.

Check temporary DB reopen, retry, conflicts, write failure and recovery, distinct plays winning each record, chart isolation, unplayed vs zero, grades and display text. Exercise real table charts and skins read-only with isolated history.

Keep stored lamp IDs 0 through 8. ID 9 is AssistEasy, ordered between Failed and LightAssistEasy. Save all finished attempts locally and mark loss. Only unassisted records compete. See [placement and eligibility](compatibility.md#seven-key-placement-and-eligibility-70). Sequence determines ties and previous, independent of clock. On first successful insert use the preceding sequence prefix even for later retries. Refresh on navigation and return, hashing at most the chart loader limit. Ignore relative XDG paths. Use FULL synchronous writes and atomic schema creation only on empty databases. Open, schema, corruption or lock errors must not reset history or prevent play while a score slot is available. Test held lock recovery, invalid databases and stale digests.

For offscreen checks in an isolated environment, follow [play](play.md) and set SEPTONE_PLAY_DIGEST to the chart row digest. Stage.LocalPlayback confirms a temporary table row through the unmodified selection skin, runs the attempt with no presses, saves twice, reopens a temporary history and renders record lines. Run the History tests for deterministic failure cases.

## Compare scoring conditions (#36)

Non-default gauge and shift pairs have their own comparison keys. Standard Normal LN keeps its original key. A survival failure that reaches Result is saved. As in BMSPlayer.STATE_FAILED, holding just START or SELECT during failure close goes directly to a new attempt without entering Result. These interrupted attempts do not produce a completed Result record.

Previous and best records use only completed attempts (including Failed) with equal chart hash and conditions, ordered by the explicit seq primary key. Layout, seed and loss remain annotations. Branches with identical effective conditions share records even if note counts differ.

The history reader uses the latest completed rule group. Selection uses the latest competitive group. An invalid latest key makes history unavailable.

Verify mixed conditions, including a newer incomplete row. Repeat with BMS and bmson using both MD5 and SHA-256 table rows.

## Score retries (#155)

The client session owns one main-thread `play::ScoreSaves` queue across songs, selection and window recreation for library or skin management. Keep up to eight failed single-song records in memory, with their original IDs and all frozen fields. Before entering Game for a scoreable attempt (including assisted play, matches, fresh play and pattern play), retry if full. If still full, return to selection with a warning instead of losing an older score. Autoplay, replay playback and courses do not consume slots.

Try each pending score once in completion order on scoring Result entry, every two seconds on that Result and on leaving it, including song retry and reroll. Use monotonic time without catch-up. Never retry in active play. Use SQLite's default zero lock wait. Disk work can still delay a pass. Defer later attempts on the same chart after an error to preserve insertion order, except for a confirmed ID conflict, which remains pending without blocking later attempts. Release successful records immediately. Retry once more at client shutdown after gameplay stops, log the remaining count and release memory. Exit loses any remaining records. There is no recovery across restarts.

Show the existing score error only for a failed or deferred current attempt. Recovery clears it and restores prior comparisons without changing match, course or replay status. Selection refresh follows the leaving pass. Selection reports the [pending queue](notices.md) without adding controls.

### Skin ownership and verification

WMII_FHD Result reads best EX (170) and chooses the white bar or best miss count (176) at load. In `Stage::draw`, reload the Result skin once on recovery with the saved comparisons, retaining scene time and replay slots. If reloading fails, log the error and keep the original skin with comparisons suppressed. The recovered score still clears the client error. The normal skin bindings own the numbers and flags. The existing client error in `Stage::draw` explains why history is unavailable. Luxe_Flat selection has no pending queue state. Use the existing play error path in `run_window` for capacity failures following confirmation or retry. No input mapping changes.

Run ScoreRetry against temporary databases. With SEPTONE_PLAY_ROOT set, LocalResult checks the original Result destinations at two seconds during failure and four seconds after entry following recovery. Run Stage.LocalPlayback for selection and chart history.
