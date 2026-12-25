# Grade course entry

[Issue #11](https://github.com/izu-san/septone/issues/11) extends [chart selection](chart-selection.md). Read the table header's flat or grouped `course` list in publication order. Each named course carries an ordered list of 1–64 MD5 or SHA-256 strings and up to 32 constraints. Ignore empty padding. Prefer a nonempty SHA-256 list. Preserve duplicates and unresolved slots. Invalid records reject that refresh and use the existing cache fallback. Require the [current cache](sp-tables.md) even for tables without courses.

Append a Courses level to each applicable table. Append plus signs if a publisher already uses that label. The fourth TSV field identifies the normalized course including its name, restrictions and ordered digests, independently of local paths. The fifth is `course:` followed by compact JSON with exactly two fields, constraint (strings) and songs as ordered pairs of digest and hex path or dash. Existing snapshot and path limits apply. Treat the payload as data and keep it out of single-song selection, history, replay and preview requests.

## Selection and ownership

[Issue #136](https://github.com/izu-san/septone/issues/136) applies the [skin ownership procedure](../development/skin-ownership.md) from #132. In Luxe_Flat music_select, default_info/parts.lua places course_info_option_panel under option 3. The five default_info_course destinations read 150–154 and animate on timer 11 from transparent at movement to settled at 300 ms. The unconditional full song title at ref 12 occupies the same space as slots two and three. GradeBar is neither a directory nor a SongBar. Leave song refs 10 and 12 empty on a course and keep the name in the bar and window title. Preserve modifier panel layering and dismissal.

In preview/navigation.lua and selection.lua, update the highlighted row before drawing, without waiting for Open. Select grade (3) exclusively among folder, song and grade. Publish only the first explicit restriction per category through the original images. Layout uses 1002–1004 (grade, mirror, random), speed 1005, judgment 1006–1007, gauge profile 1010–1014 and LN type 1015–1017. The skin has no separate grade-only image. Leave unrelated switches alone. Use the same bounded course::describe decoder as entry. Invalid payloads retain the bar type with empty details. Unknown rules block launch.

Expose ordered slots at 150–159, including repeats. Prefer the first table title matching the digest. For local files without a table title, CourseTitles verifies the digest and decodes the chart title off the menu thread. Never use a filename as the title. Use ---- while unknown and prefix unresolved slots with (no song). Clear obsolete slots and restrictions on movement. Each VM owns one future and the latest queued replacement. Stop superseded reads between operations, discard late results and join at shutdown. No score or playback requests are needed for these fields.

## Entry

Keyboard and controller navigation and clickable bars route through window_input.cpp to SelectionWindow::open. One manual Open captures the version, device and active options in WindowLaunch and starts course::Entry. Ignore duplicate confirmations while checking. Keep one future and the latest queued replacement. Check each regular file and digest before decoding the same bytes with branch seed zero and constructing the playback timeline. Report unavailable, changed, invalid or unsupported songs by position. The selection destinations have no check progress, failure reason or save recovery action. Use the existing footer while checking and the existing status area for errors and save retry. Omit the effective-settings summary and second confirmation. The skin retains the original restrictions and saved options.

Back cancels a live check before normal parent navigation. Movement, replacement, panel or editor entry, lost focus and shutdown cancel pending launch. Reject late results, changed settings or version, modal conflicts and pending writes. Join the future on exit. After queued events, consume a successful plan once and [run the course](course-run.md). A failed check creates no attempt. Confirm again after fixing the problem to retry. An outstanding save consumes confirmation for save retry only.

## Reference

Compared against beatoraja `e58f5f889784d3efd5891bb98b1e1615f5faed30` under `src/bms/player/beatoraja`. Tests use self-authored fixtures.

- `MusicSelector` clears song data outside SongBar. `skin/SkinProperty` and `skin/property/{Boolean,String}PropertyFactory` define grade switches and ten course title slots.
- `TableDataAccessor` flattens groups. `select/BarRenderer` uses grade and missing bars. Preserve original skin geometry and use the client status panel for entry feedback.
- `CourseData.validate` keeps the first constraint of each category. Preserve speed, judgment, gauge profile and LN restrictions. Reject unknown nonempty rules to avoid silently admitting an unsupported course.
- `select/MusicSelector` forces normal for grade, permits mirror only when already selected for grade_mirror and resets options above 5 to normal for grade_random. Leave saved settings unchanged.
- `play/GrooveGauge` maps ordinary gauge indices 0–2 to Class, 3 to EX Class and 4–5 to EX Hard Class. Keep the profile independent of the gauge index. Default to the seven-key profile.

Run the table and CourseTest suites. Check repeated slots, stale files, missing songs, non-seven-key modes, every layout and gauge, and navigation with the original selection skin. Keep physical release qualification in [#48](https://github.com/izu-san/septone/issues/48) after software completion.
