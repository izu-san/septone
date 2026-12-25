# Player settings (#37)

## Selection and capture

F2 opens an opaque settings screen in the selection window. Scale the 960 by 540 design to its output. Freeze the current selection, including folders. Show categories on the left, all rows and values of the current category on the right, pending changes, fixed help, conflicts and save errors.

| Category | Rows in order |
| --- | --- |
| Song selection | Move up, Move down, Open, Parent folder |
| Play keys | Keys 1 through 7, Scratch |
| Commands | START, SELECT, Leave song |
| Playback | Master volume, Music, Keysounds, Effects, Normalize charts (see [audition](audition.md)) |
| Audio | Output, Request, Reconnect |
| Display (after Turntable) | Monitor, Mode, Resolution, Refresh, VSync, FPS cap |

Left and Right jump to the first row of the adjacent category. Up and Down step within the keyboard and playback, audio or controller group. Click any sidebar category to switch directly. Both wrap. Enter starts capture or decreases volume by ten points (zero wraps to 100) in the keyboard and playback group. Valid edits outside Display save immediately. F5 stages a full reset including selection options. Only F10 commits that reset, even after a volume edit. Escape returns without reverting saved edits. F10 applies pending changes and closes. See [controller setup](controller-ux.md). Bindings and prompts update immediately. Media changes take effect at the next chart load. Keep the draft open on save failure. These editor controls are fixed.

Only fresh key-down events bind. Ignore releases for commands. Require a fresh movement press after capture or focus loss. During capture F2 aborts and focus loss ends capture. Bind physical US letters, top-row digits, arrows, Enter, Backspace, Escape or Space. Ignore modifier state and logical layout. Other keys including modifiers alone, F5 and F10 show an error. Both Enter keys share one binding. Capture stores RETURN (40) and loading rejects KP_ENTER (88). Only Up and Down repeat in the editor, following a fresh press in the same view. Category jumps require a new press. Reset movement on release, focus loss or a modal transition.

| Context | Default bindings |
| --- | --- |
| Selection | Up/Down move, Enter opens, Backspace goes up |
| System | Q for START, W for SELECT, Escape leaves |
| Game | Z S X D C F V play keys 1–7, A scratches in one direction, use Up and Down to scroll both ways in selection |
| Results | Hold 5 to reroll, 7 to retry, 6 switches graphs |

See [single-song navigation](play.md) for screen transitions. Keep the original selection keyboard shortcuts ahead of lane aliases in selection. Reserve system buttons across contexts. Name conflicting bindings and refuse F10 until resolved. Default to visible BGA and 100% volume.

## Local profile

Use `$XDG_CONFIG_HOME/septone/settings.conf` with an absolute base, falling back to `$HOME/.config` with an absolute home. Missing files use defaults without writing. Invalid, unreadable or symlink files and unresolved paths use defaults with a visible warning to move settings.conf aside and restart. F10 refuses to write or apply and keeps the draft and warning visible and Escape remains available.

Use one layout of at most 2048 ASCII bytes. Start with `settings` and a space.
Store 15 scancodes (Up, Down, Open, Parent, START, SELECT, Leave, seven
keys and Scratch), BGA visibility, volume and the map flag. A map contains
its GUID and 15 button slots in keyboard order plus Scratch 2 (16 total). Only START,
SELECT, play keys and scratch buttons can be bound. Append calibration
count and records, display fields (below), play mode, duration, cover, lift, SUDDEN+ and LIFT flags,
gauge, shift, HS-FIX, speed, assist flags, display timing plus 500,
auto timing, automatic BGA and gauge floor. Always include the requested
audio buffer size and a 00 prefix followed by the lowercase hex bytes of
the UTF-8 node name. The prefix alone means system default. Append `fade` and music, keysound, effects and normalization values when any differ from 100, 100, 100 and 0 respectively.

Reject other formats. Use defaults and warn that changes cannot be saved
until the file is moved aside and the client restarted. Selection options
can still change for the session. Preserve the existing file.

Create missing directories with the process umask. Check existing file writability with access(W_OK) before creating the temporary file. Refuse to save on that failure or a read-only directory. Write a private sibling with mkstemp, check write, sync and close, then atomically rename before publishing. On failure remove the temporary file and retain the old profile and active settings. Replacement publishes a new private inode (0600 subject to umask). Existing hard links keep the old contents. Use a trusted directory. Parent symlinks and concurrent path substitution are outside the protection provided here. Concurrent writers are unsupported and the last save may win. No crash durability guarantee.

## Display (#119)

The [ownership inventory and verification plan](https://github.com/izu-san/septone/issues/119#issuecomment-8021941274) cover selection and the stage. Only the F2 page edits the client window. Enter cycles each setting. Windowed sizes fit the usable desktop. Borderless uses the desktop mode. Exclusive cycles SDL fullscreen resolutions and their available rates, including fractional rates. VSync requests synchronized swaps where available. Software stages pace to refresh with the existing 144 Hz fallback for unknown rates. An explicit FPS ceiling also limits frame starts. Unlimited removes that ceiling. Menu animations keep their own cadence.

F10 tests a changed display configuration. Confirm with F10 within 15 seconds to save. Escape or timeout restores the previous live configuration. Save failure restores it and keeps the draft. Other immediate saves preserve the saved display fields. Alt+Enter outside Settings switches between borderless and windowed on the current display for this session, including during play. The song clock continues during window synchronization. F10 on Display can retry the saved setup after a toggle or recovery.

Restore preferences on launch. Failed transitions and output loss request a centered primary window up to 960 × 540. Launch with `SEPTONE_SAFE_WINDOW=1` to bypass the saved mode. SDL calls stay on the main thread. Each stage receives pixel dimensions atomically and fits its 16:9 canvas inside them. Selection fits the authored aspect ratio. Black margins have no pointer targets. The settings page retains Prism margins.

Store seven decimal fields after calibration records. Use a 64-bit FNV-1a fingerprint of the SDL display name (zero selects primary, increment to skip zero and collisions in enumeration order), mode (0 windowed, 1 borderless, 2 exclusive), width, height, refresh in millihertz (zero outside exclusive), VSync flag and FPS cap (zero for unlimited). Identically named monitors depend on enumeration order. Earlier profiles lack these fields. Leave them untouched and block saving until moved aside and the client restarted.

## Verification

Exercise temporary profile round trips and failures, modal transitions and conflicts, selection row preservation, restored controls and prompts, held keys, retries and focus loss. Exercise real assets only in isolation.

Check category navigation and binding persistence. Capture each category, pending edits, capture, conflicts and failure states with isolated SDL dummy output and a temporary home. Never access the active desktop.

## Prism visual design

Follow the [Prism design guide](../development/prism.md). Use a chevron on the focused row, seven slanted logo bars and seven static spectrum curves. At 960 by 540 provide three columns for categories, current values with row count and a contextual diagram with help. Keep fixed key hints at the bottom. Show unsaved changes, profile and capture errors and conflicting action names without hiding controls.

For Play keys show the 1P turntable on the left and seven staggered buttons with the current draft bindings. Outline the selected control and highlight its matching row. This illustrates physical positions, independent of song layout or connected devices. Use a keycap for other keyboard actions and show the current master volume for playback. Keep bindings, focus handling, file format, skin rendering and gameplay unchanged. Check diagram focus, navigation and rebinding using isolated SDL dummy captures, including long labels and simultaneous errors.

At design size place the header above y=67, footer from y=480 and column dividers at x=210 and 544. The 1P diagram occupies (567,137) to (926,318), with scratch centered at (641,223), odd keys below even keys, and a static spectrum below the help text. Use system sans fonts with bounded widths. Fit the frame proportionally with opaque indigo margins. Verify geometry independently of font rasterization.

The diagram has no independent focus. It mirrors the selected row and draft values, including after reset or cancel. During capture use "..." on the key and show the request in the help area. Compact labels use the existing US names (Esc, Bksp, Enter, Space and direction names), fitting each cap. Reserve the header center for two single-line notices in the warning color, shrinking to fit. Name the first conflicting pair in profile order and show the current error or profile warning beneath it. Transient capture errors take priority over the profile warning. Indicate pending changes separately on the right. Show when Apply is blocked. Keep the diagram static and independent of skin assets, hardware state and chart mapping.

## Controller bindings (#38)

Open settings with F2 and choose Controller system in the sidebar. F3 remains a shortcut. Tab cycles through connected SDL joysticks and Off. Use the instance number, device name and last raw button and axis events to identify a controller. Enter waits for a fresh button press or a turn on a scratch row. F2 cancels capture and Delete clears the row. Both require a connected device to bind or clear. The two scratch buttons share one lane. Assign distinct buttons within each context, including the two scratch rows. Keyboard input stays available.

Tab retains draft assignments per GUID until the editor closes or resets. Escape discards only unsaved changes. A completed binding saves the selected map and advances the focus. F10 saves only the selected map and the keyboard and media settings. Off deletes the controller map on apply. Zero means unbound and 1–256 represent SDL buttons 0–255. The controller page has System buttons, Play keys and Turntable categories.

The GUID identifies a model in a particular mode. It can change with mode or driver. A unique match follows enumeration changes. Once identical devices appear, automatic matching for that GUID stops for the session. Select an instance with Tab and apply. An explicit selection lasts until that instance disconnects or the client exits. A different unit of the same model connected alone at startup cannot be distinguished. Loss of routing releases controller holds while preserving keyboard holds. Focus loss and retry clear all lanes. A held button must be released before it triggers again.

On opening a joystick, treat the first 100 ms of button reports as initial state. Release held buttons and press again at or after the cutoff. A backend that first reports a held button later can still look like a fresh press. After a disconnect, the next device added with that GUID in the same session must report a release for each button before that button can register a press. Multiple outstanding disconnects for one GUID count once. This can consume the first tap of each button. Use SDL event timestamps in nanoseconds, track focus in queue order and ignore presses from before the return to selection.

### Physical observations

In the [isolated Linux USB check](https://github.com/izu-san/septone/issues/38#issuecomment-7934760496), the joystick interface reported seven independent keys, a simultaneous seven-key hold of about three seconds, release and two menu buttons. Turning the platter moved one absolute axis. No digital scratch button appeared during that step. Use the turntable calibration below only if the SDL monitor shows a full-range cyclic axis. Bind Scratch and Scratch 2 only to actual buttons. Keyboard-emulating modes use keyboard bindings. Hats are unsupported.

The check covered one USB mode. Other modes, physical SDL numbering, startup timing and end-to-end hardware play remain unverified. Assign START and SELECT manually using the monitor. Before adding a preset, verify the mode, scratch signal, simultaneous presses and disconnect during a long note on an isolated test system. For a separately authorized hardware check, follow the [desktop protection rules](../../AGENTS.md#mandatory-desktop-protection). Compare the SDL event clock with the open timestamp and report aggregate early and accepted presses only. Follow [#40](https://github.com/izu-san/septone/issues/40) for the full physical route.

### Virtual restart check

At `51e216b` on Linux with SDL 3.4.22, four fresh processes passed the following check. Run only in an isolated namespace with no host devices, displays or session bus. Share one initially absent temporary profile across processes. In each process initialize SDL joystick support, verify zero devices and construct a settings editor from that profile. Attach virtual arcade pads with 16 buttons, two axes and distinct product IDs for models A and B. Drain SDL events through `Editor::joystick` with simulated focus after each operation. Wait 120 ms after attachment before pressing buttons.

1. Attach A then B. Select A with F2, F3 and Tab. Capture buttons 9 and 10 for START and SELECT, 0–6 for the keys and 7–8 for the two scratch rows. Check button activity and axis 0 at 4000 in the monitor. Apply with F10.
2. Attach B then A. Verify that A resolves automatically with all eleven bindings intact.
3. Attach B then two copies of A. Verify that neither copy is selected and a press is ignored. Open F2 and F3, press Tab three times to select the second copy and apply with F10.
4. Repeat step 3 after restart. The previous instance choice must have expired.

In every process verify that only the selected device routes presses, hold all eleven buttons together and check each press and release against the saved map. In steps 3 and 4 finally detach the selected copy and verify that no device is selected while the other copy remains connected. These checks exercise the editor and SDL event queue. They do not measure physical latency or exercise both application windows.

## Turntable (#39)

Choose Turntable in the F2 sidebar. Tab selects the device. Enter cycles the selected value. Delete resets that model's calibration. Valid calibration edits save immediately. F5 stages a full reset for F10. Escape discards only unsaved changes. Keep the #38 single active button map. Save calibrations independently by model and mode GUID, including across Off. Identical units share calibration and still require explicit routing when ambiguous.

| Setting | Choices | Default |
| --- | --- | --- |
| SDL axis | Off or 0 through 15 | Off |
| Direction | Normal or inverted | Normal |
| Travel in counts | 128, 256, 512, 1024, 2048 | 512 |
| Noise in counts | 0, 16, 32, 64 | 32 |
| Stop in ms | 50, 100, 150, 200 | 100 |

Use the raw monitor to identify a full-range cyclic SDL axis (-32768 through 32767). Missing axes do nothing. Relative and partial-range axes are unsupported. Check the last detected direction after a turn. Decrease travel to respond sooner. The displayed minimum rate is travel divided by stop duration. Allow extra speed for sampling and discarded overshoot. Steady drift reaching the configured travel within that time cannot be distinguished from a turn.

### Timestamped motion

Use SDL3 event nanoseconds converted by audio::capture on the main thread. After the #38 opening guard (100 ms), focus regain, routing change or new active attempt, consume the first eligible position as a baseline. This deliberately loses the first movement if there is no initial report. Take the shortest signed delta modulo 65536. A magnitude above 16384 resets the baseline and partial travel without extending the hold. Faster movement can alias. Ignore deltas up to the noise setting relative to the last accepted position.

Accumulate consecutive accepted deltas of the same sign. Start a new sum on sign change or at one stop period from the first delta. Crossing travel confirms motion at that event time, discards overshoot and schedules release after one stop period. Continuous rotation must confirm again before that deadline. Process release and clear partial movement at equality before new input, including when the next tick is late. Threshold detection adds travel time and sampling delay.

### Judgment and sounds

Compare [#6 scoring](scoring.md) with beatoraja 83574048ba489082eb46df7fe9806b464bf1f526, JudgeManager.java lines 354–380 and 490–550. Distinct presses can target notes. Repressing during ordinary LN keeps processing. Opposite-direction BSS termination is specific to unsupported note types. Septone supports ordinary LN only.

At that same pin, input/BMControllerInputProcessor.java lines 230–240 and 444–491 (analog version 2) expose separate direction buttons. Reversal drops the active direction before another activation. JudgeManager.java lines 340–380 and 523–580 process changes in key order. Releasing the starting key can end an ordinary LN before the opposite press, even though a press alone would preserve it. For a perfect head at 0 and tail at 1000 ms, a release at 20 ms without a same-update re-press gives BAD under the #6 zero-margin rules. The starting direction owns an ordinary scratch hold. Releasing that direction judges its tail even if the other direction is active. Keyboard and Scratch are positive, Scratch 2 negative. Same-direction sources overlap until all release. A second direction alone does not end the hold. An axis reversal releases its previous direction and activates the new direction at the same timestamp. See the reversal tests in settings_test.cpp.

Apply the [FIFO checkpoint rules](scoring.md#fifo-checkpoints-94) to ordinary LN releases. A same-time axis reversal cancels the pending release. A later attack cannot cancel a settled BAD. Final release auditions the nearest up sound. Preserve #6 automatic tails and existing sound selection (earlier wins ties, silence without samples). Routing loss including unplug immediately clears controller sources. Focus loss clears all sources. Both submit final releases at event time without sound. Retry starts empty.

### Profile and checks

Keep up to 16 unique calibration records. Each stores GUID, axis plus one (0 disables), inversion (0/1), travel, noise and stop ms. Refuse a seventeenth record without writing.

Replay synthetic timestamped traces for drift, slow and fast changes, wraps, discontinuities, digital overlaps, LN deadlines, focus loss and disconnect. Verify calibration editing, corruption and restart in temporary profiles. Distinguish these checks from physical observations.

### Isolated observation

At f79b217 on Linux, identify the approved dedicated joystick by its sysfs instance before launch. In a new mount, PID and network namespace expose only that node to a static sampler restricted by seccomp to nonblocking read-only open and EVIOCGABS for X and Y (no read, grab or writes to the device). Poll every 2 ms for 26 s under a 28 s timeout. Check whether slow turns, alternating motion and stopping produce cyclic positions. Verify process exit. A first stationary run had no changes. In a separately authorized run both ranges were -127..127. X changed 717 times, mostly unit steps with one wrap in each direction and no changes in the final eight seconds. Y did not change. This identifies a cyclic candidate, not SDL ordering, physical orientation, latency, unplug behavior or end-to-end play. With full-range scaling a step is about 258 counts and crossing the seam itself may be just one count. Choose travel above a single noisy step. No preset is inferred.

For a separate isolated SDL check, attach a two-axis virtual arcade pad, open it via the editor, select its GUID and enable axis 0. After the opening guard, send positions 4000 then 5000 with default travel and pump events after each. Check a scratch press, detach, test a zero sample before processing removal and drain the queue. The disconnected handle rejected the sample and the lane released without another judgment. A real backend reporting a reset while still connected could present that reset as motion.

## Single-song gauge options (#41)

Use panel 1 keys 1 and 2 for layout and 3 for gauge. Panel 3 key 2
cycles None, Continue, Survival to Groove, Best Clear and Select to Under.
Use signed selection event 341 in the START+SELECT panel to
cycle Assist Easy, Easy and Normal. Expose the committed value as 341
outside modal settings. Follow PlayerConfig, EventFactory and
AbstractGrooveGauge at e58f5f88. For Best and Under choose the highest
qualified gauge from min(current, floor) through Hazard or the selected
gauge respectively, falling back to that lower bound. Other shifts ignore
the floor. Courses are outside single-song play.

Verify all floors with misses, gauge changes and failure, profile restart,
replay and both retries. Preserve the chosen floor as a score condition for
Best and Under even when the effective lower bounds coincide. Retain other
keys. Unlike upstream
configuration clamping, reject missing or invalid new fields through the
existing profile warning and replay error paths. Never overwrite invalid
profiles or save invalid options.

## Selection controls (#130)

In the START+SELECT panel, key 1 cycles BGA (72), key 3 toggles automatic
display timing (75) and keys 5/7 adjust display timing by −1/+1 ms (74).
A manual change disables auto timing. Luxe_Flat also exposes SUDDEN+ (330),
LIFT (331) and gauge floor (341) as clickable controls. Keep these controls
in selection and save changes via the normal profile path. See
[timing compatibility](compatibility.md#judgment-and-display-timing-44-130).

## OBS browser sources

Under F2 → Audio, Enter toggles OBS overlay or increments OBS port. Backspace decrements the port. Hold Shift for steps of 100. Settings autosave and take effect after restarting Septone. The status and URLs refer to the current server while running. Use two transparent 1920 × 1080 browser sources, one per URL. If OBS starts first, refresh both sources after Septone starts. See [local OBS browser sources](obs.md) for the protocol and failure behavior.

Place the game capture at (16, 16) scaled to 1600 × 900. Place both browser sources at (0, 0) with history above live. The history panel appears in the right column only when a chart is selected. During play this space shows score and judgments. The seven pre-play lane numbers assume the reference 1P layout.

For the display digits, install [Oxanium](https://fonts.google.com/specimen/Oxanium) locally on the OBS computer and restart OBS. This is optional. The overlay falls back to Adwaita Sans, Noto Sans and system fonts. Install Noto Sans CJK JP for Japanese titles if needed. The browser sources make no external font requests.
