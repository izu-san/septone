# Grade course entry

[Issue #11](https://github.com/izu-san/septone/issues/11) extends [chart selection](chart-selection.md). Read the table header's flat or grouped `course` list in publication order. Each named course carries an ordered list of 1–64 MD5 or SHA-256 strings and up to 32 constraints. Ignore empty padding. Prefer a nonempty SHA-256 list. Preserve duplicates and unresolved slots. Invalid records reject that refresh and use the existing cache fallback. Old row-only caches still work for ordinary charts. Refresh online once to acquire courses.

Append a Courses level to each applicable table. Append plus signs if a publisher already uses that label. The fourth TSV field identifies the normalized course including its name, restrictions and ordered digests, independently of local paths. The fifth is `course:` followed by compact JSON with version 1, constraint strings and songs as ordered pairs of digest and hex path or dash. Existing snapshot and path limits apply. Treat the payload as data and keep it out of single-song selection, history, replay and preview requests.

Confirming starts one background check. A different confirmation replaces the queued request and cancels the running one. Navigation or changing settings discards pending results and requests cancellation between songs. The menu owns the future and joins on exit. Verify each regular file and digest before decoding the same bytes with branch seed zero and constructing the playback timeline. Report the first unavailable, changed, invalid or unsupported song by its one-based position. Show effective settings only after all songs pass. No audio preparation, score writes or gameplay occur here. [Issue #12](https://github.com/izu-san/septone/issues/12) must revalidate the actual files and branches at launch and handle gauge carryover, course play and separate records.

## Reference

Compared against beatoraja `e58f5f889784d3efd5891bb98b1e1615f5faed30` under `src/bms/player/beatoraja`. Tests use self-authored fixtures.

- `TableDataAccessor` flattens groups. `select/BarRenderer` uses grade and missing bars. Preserve original skin geometry and use the client status panel for entry feedback.
- `CourseData.validate` keeps the first constraint of each category. Preserve speed, judgment, gauge profile and LN restrictions. Reject unknown nonempty rules to avoid silently admitting an unsupported course.
- `select/MusicSelector` forces normal for grade, permits mirror only when already selected for grade_mirror and resets options above 5 to normal for grade_random. Leave saved settings unchanged.
- `play/GrooveGauge` maps ordinary gauge indices 0–2 to Class, 3 to EX Class and 4–5 to EX Hard Class. Keep the profile independent of the gauge index. Default to the seven-key profile.

Run the table and CourseTest suites. Check repeated slots, stale files, missing songs, non-seven-key modes, every layout and gauge, and navigation with the original selection skin. Keep physical release qualification in [#48](https://github.com/izu-san/septone/issues/48) after software completion.
