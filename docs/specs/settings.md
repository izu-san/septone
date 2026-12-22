# Player settings (#37)

## Selection and capture

F2 opens an opaque settings screen in the selection window. Scale the 960 by 540 design to its output. Freeze the current selection, including folders and history. Show categories on the left, all rows and values of the current category on the right, pending changes, fixed help, conflicts and save errors.

| Category | Rows in order |
| --- | --- |
| Song selection | Move up, Move down, Open / Start, Parent folder, Score history |
| Play keys | Keys 1 through 7, Scratch |
| Commands | Cycle layout shortcut, Leave song, Toggle BGA, Retry song, Reroll random lanes, Retry score save |
| Audio & video | Master volume, Show BGA |

Left and Right jump to the first row of the adjacent category. Up and Down step across category boundaries. Both wrap. Enter starts capture, decreases volume by ten points (zero wraps to 100) or toggles BGA. F5 resets the entire draft, Escape discards and F10 applies and closes. Bindings and prompts update immediately. Media changes take effect at the next chart load. Keep the draft open on save failure. These editor controls are fixed.

Only fresh key-down events bind. Ignore releases for commands. Require a fresh movement press after capture or focus loss. During capture F2 aborts and focus loss ends capture. Bind physical US letters, top-row digits, arrows, Enter, Backspace, Escape or Space. Ignore modifier state and logical layout. Other keys including modifiers alone, F5 and F10 show an error. Both Enter keys share one binding. Capture stores RETURN (40) and loading rejects KP_ENTER (88). Only Up and Down repeat in the editor, following a fresh press in the same view. Category jumps require a new press. Reset movement on release, focus loss or a modal transition.

| Context | Default bindings |
| --- | --- |
| Selection | Up/Down move, Enter opens, Backspace goes up, H shows history |
| Decide | Right cycles layout, Enter starts, Escape leaves |
| Game | Z S X D C F V play keys 1–7, A scratches, B toggles BGA, R retries, N rerolls, Escape leaves |
| Results | S retries a failed score save, R retries play, N rerolls, Escape leaves |

Open and start share a binding. Leave, retry and reroll each share one binding across their contexts. The table above defines context membership. Actions conflict exactly when they share a context and binding. Name the conflicting pair and refuse F10 until the player completes the swap manually. Derive prompts from the active map. Ignore repeated lane presses, release held lanes on focus loss and start retries with no held lanes.

Default to visible BGA and 100% volume. Lane layout is a song option outside settings. Keep the existing Decide shortcut until the Luxe_Flat START-hold options flow (#41). Each new Decide starts at NORMAL. Retry and reroll preserve the chosen mode. Retry restores configured visibility. Scale fresh BGM and keysound PCM once before any attempts. Zero mutes while playback continues. Display settings and the audio probe are outside this feature.

## Local profile

Use `$XDG_CONFIG_HOME/septone/settings.conf` with an absolute base, falling back to `$HOME/.config` with an absolute home. Missing files use defaults without writing. Invalid, unreadable or symlink files and unresolved paths use defaults with a visible warning to repair settings.conf and restart. F10 refuses to write or apply and keeps the draft and warning visible and Escape remains available.

Load and Apply share all validation. Allow at most 512 ASCII bytes. Version 1 requires exactly 23 whitespace-separated unsigned decimal tokens with optional leading zeros independent of display order.

| Positions | Contents |
| --- | --- |
| 1 | Version 1 |
| 2–8 | SDL3 scancodes for Up, Down, Open, Parent, History, Layout shortcut, Leave |
| 9–16 | Keys 1 through 7 and Scratch |
| 17–20 | Toggle BGA, Retry, Reroll, Retry score save |
| 21 | Reserved former layout slot. Validate 0 through 2, ignore and always write zero |
| 22–23 | BGA visibility (0 or 1), volume (0 to 100 in steps of 10) |

Create missing directories with the process umask. Check existing file writability with access(W_OK) before creating the temporary file. Refuse to save on that failure or a read-only directory. Write a private sibling with mkstemp, check write, sync and close, then atomically rename before publishing. On failure remove the temporary file and retain the old profile and active settings. Replacement publishes a new private inode (0600 subject to umask). Existing hard links keep the old contents. Use a trusted directory. Parent symlinks and concurrent path substitution are outside the protection provided here. Concurrent writers are unsupported and the last save may win. No crash durability guarantee.

## Verification

Exercise temporary profile round trips and failures, modal transitions and conflicts, selection row preservation, restored controls and prompts, held keys, retries and focus loss. Exercise real assets only in isolation.

Check category navigation and legacy slot compatibility. Capture each category, pending edits, capture, conflicts and failure states with isolated SDL dummy output and a temporary home. Never access the active desktop.

## Prism visual design

Follow the [Prism design guide](../development/prism.md). Use a chevron on the focused row, seven slanted logo bars and seven static spectrum curves. At 960 by 540 provide three columns for categories, current values with row count and a contextual diagram with help. Keep fixed key hints at the bottom. Show unsaved changes, profile and capture errors and conflicting action names without hiding controls.

For Play keys show the 1P turntable on the left and seven staggered buttons with the current draft bindings. Outline the selected control and highlight its matching row. This illustrates physical positions, independent of song layout or connected devices. Use a keycap for other keyboard actions and show the current level or BGA state for media. Keep bindings, focus handling, file format, skin rendering and gameplay unchanged. Check diagram focus, navigation and rebinding using isolated SDL dummy captures, including long labels and simultaneous errors.

At design size place the header above y=67, footer from y=480 and column dividers at x=210 and 544. The 1P diagram occupies (567,137) to (926,318), with scratch centered at (641,223), odd keys below even keys, and a static spectrum below the help text. Use system sans fonts with bounded widths. Fit the frame proportionally with opaque indigo margins. Verify geometry independently of font rasterization.

The diagram has no independent focus. It mirrors the selected row and draft values, including after reset or cancel. During capture use "..." on the key and show the request in the help area. Compact labels use the existing US names (Esc, Bksp, Enter, Space and direction names), fitting each cap. Reserve the header center for two single-line notices in the warning color, shrinking to fit. Name the first conflicting pair in profile order and show the current error or profile warning beneath it. Transient capture errors take priority over the profile warning. Indicate pending changes separately on the right. Show when Apply is blocked. Keep the diagram static and independent of skin assets, hardware state and chart mapping.

## Controller bindings (#38)

Open settings with F2 and switch editors with F3. Tab cycles through connected SDL joysticks and Off. Use the instance number, device name and last raw button and axis events to identify a controller. Enter waits for a fresh button press. F2 cancels capture and Delete clears the row. Both require a connected device to bind or clear. The two scratch buttons share one lane. Assign distinct buttons within each context, including the two scratch rows. Keyboard input stays available.

Tab retains draft assignments per GUID until the editor closes or resets. Escape discards the entire draft. F10 saves only the selected map and the keyboard and media settings. Off deletes the controller map on apply. With a map, write version 2 using the version 1 fields followed by a nonzero 32-character lowercase hexadecimal SDL GUID and 20 decimal button values in the original action order plus Scratch 2. Zero means unbound and 1–256 represent SDL buttons 0–255. Without a map write version 1. Older clients reject version 2.

The GUID identifies a model in a particular mode. It can change with mode or driver. A unique match follows enumeration changes. Once identical devices appear, automatic matching for that GUID stops for the session. Select an instance with Tab and apply. An explicit selection lasts until that instance disconnects or the client exits. A different unit of the same model connected alone at startup cannot be distinguished. Loss of routing releases controller holds while preserving keyboard holds. Focus loss and retry clear all lanes. A held button must be released before it triggers again.

Tested with simulated events and SDL's virtual joystick on Linux. No physical connection mode has been verified. Keyboard-emulating modes use keyboard bindings. Hats and analog scratch conversion are outside this feature. Before adding hardware presets, verify each mode on an isolated test system, including the scratch signal type, simultaneous presses and unplug during a long note. Report only aggregate results.

On opening a joystick, treat the first 100 ms of button reports as initial state. Release held buttons and press again at or after the cutoff. A backend that first reports a held button later can still look like a fresh press. Check this during isolated hardware verification. Use SDL event timestamps in nanoseconds, track focus in queue order and ignore presses from before the return to selection. Tab lists connected devices and Off. Escape closes settings and discards all edits, including Off and device choice. During hardware verification compare the SDL event clock with the open timestamp and report aggregate early and accepted presses only.
## Turntable (#39)

Open F2 → F3 → Turntable. Tab selects the device. Enter cycles the selected value. Delete resets that model's calibration. F5 resets the whole draft, Escape cancels and F10 applies. Keep the #38 single active button map. Save calibrations independently by model and mode GUID, including across Off. Identical units share calibration and still require explicit routing when ambiguous.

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

At that same pin, input/BMControllerInputProcessor.java lines 230–240 and 444–491 (analog version 2) expose separate direction buttons. Reversal drops the active direction before another activation. JudgeManager.java lines 340–380 and 523–580 process changes in key order. Releasing the starting key can end an ordinary LN before the opposite press, even though a press alone would preserve it. For a perfect head at 0 and tail at 1000 ms, a release at 20 ms without a same-update re-press gives BAD under the #6 zero-margin rules. Septone deliberately keeps a confirmed reversal continuous, so continued rotation through the tail earns the head grade at 1000001 µs. This is a source comparison and a local differential replay, not a JVM conformance claim.

Keyboard and Scratch are positive, Scratch 2 negative. Digital buttons have no pulse extension. The first attack presses lane 7. While held, a fresh opposite attack updates the remembered direction. Outside an active LN it targets another head and auditions the nearest down sound. During LN it does neither. Same-direction overlaps and hold refreshes do nothing. Releases leave the last attack direction unchanged until all sources release. This aggregate overlap policy extends the offline alternating-edge contract only for live play.

Final release judges an active LN at release time and auditions the nearest up sound. Preserve #6 automatic tails and existing sound selection (earlier wins ties, silence without samples). Routing loss including unplug immediately clears controller sources. Focus loss clears all sources. Both judge final releases at event time without sound. Retry starts empty.

### Profile and checks

Without calibration records retain versions 1 and 2. Version 3 uses the common fields through volume, a 0/1 map flag, the version 2 GUID and buttons if present, a count (1–16), then unique records of GUID, axis plus one (0 disables), inversion (0/1), travel, noise and stop ms. Apply the same validation on load and save. Reject malformed data under the original profile safeguards and refuse a seventeenth record without writing. Allow 2048 bytes for version 3. Canonical output fits within 1200 bytes including separators (92 common, 2 flag, 113 map, 3 count, at most 50 per record and a newline).

Replay synthetic timestamped traces for drift, slow and fast changes, wraps, discontinuities, digital overlaps, LN deadlines, focus loss and disconnect. Verify calibration editing, corruption and restart in temporary profiles. Distinguish these checks from physical observations.

### Isolated observation

At f79b217 on Linux, identify the approved dedicated joystick by its sysfs instance before launch. In a new mount, PID and network namespace expose only that node to a static sampler restricted by seccomp to nonblocking read-only open and EVIOCGABS for X and Y (no read, grab or writes to the device). Poll every 2 ms for 26 s under a 28 s timeout. Check whether slow turns, alternating motion and stopping produce cyclic positions. Verify process exit. A first stationary run had no changes. In a separately authorized run both ranges were -127..127. X changed 717 times, mostly unit steps with one wrap in each direction and no changes in the final eight seconds. Y did not change. This identifies a cyclic candidate, not SDL ordering, physical orientation, latency, unplug behavior or end-to-end play. With full-range scaling a step is about 258 counts and crossing the seam itself may be just one count. Choose travel above a single noisy step. No preset is inferred.

For a separate isolated SDL check, attach a two-axis virtual arcade pad, open it via the editor, select its GUID and enable axis 0. After the opening guard, send positions 4000 then 5000 with default travel and pump events after each. Check a scratch press, detach, test a zero sample before processing removal and drain the queue. The disconnected handle rejected the sample and the lane released without another judgment. A real backend reporting a reset while still connected could present that reset as motion.

## Controller-only route (#40)

After initial setup, bind all five selection actions and a sixth controller-only Settings button. Add it after History in the controller editor. Store Settings as a 21st button after Scratch 2 in version 4 (version 3 structure, mapped required, zero calibration records allowed). Otherwise keep writing versions 1–3. Reject selection conflicts. Existing profiles start with Settings unbound.

Settings opens the editor at Master volume. Up and Down step through rows, Open edits media, Parent discards, History applies and Settings switches between keyboard/media and controller pages. Use the committed selection map until apply. Open on a controller row edits calibration or captures the next fresh button, including menu buttons. Keyboard binding, device selection, clearing and reset remain keyboard setup operations. Preserve keyboard recovery and capture cancellation. Ignore controller commands during keyboard capture. Require the active routed device for navigation and avoid editing a different device by accident.

Keep selection, Decide layout cycling, play, results, retry, RANDOM reroll and history on existing context maps. Require fresh presses across screens, ignore initial reports and release controller holds on routing loss. Test profile reload, navigation and capture, overlapping bindings across contexts, held presses, unplug and reconnect. Exercise the route with local charts and skins after restart. Record simulated and isolated physical evidence separately. Leave M3 pending without physical verification.

Settings is selection-only and may share a lane button. Use version 4 exactly when Settings is bound or a retry command shares a play key. Require 0–256 for that slot, 0–16 calibrations and at most 2048 bytes. Off drops the entire map. Older clients reject version 4.

Each press acts once, including across page changes, apply and discard. Use the same wrapping row order as the keyboard. Ignore Open on keyboard bindings. Settings acts like F3 (including access to Turntable). Axes never navigate or bind. Allow temporary conflicts for swaps. History uses F10 validation and additionally requires all six selection bindings. Ignore navigation if the draft device differs from the active instance, including Off. Keyboard setup can still capture from the draft device. Disconnect cancels controller capture and keeps the draft.

Automatic recovery covers a unique unchanged GUID. Ambiguity or mode changes still require setup. On reconnect, require an observed release per button before accepting its presses, including buttons held at initialization. This can consume a first tap. Keep the startup guard from #38. Check held Open, Retry, chords, scratch and unplug during a long note on hardware only with explicit permission and filtered read-only events in an isolated environment with private output and temporary home. Publish only aggregates, excluding device identifiers, paths and event data. Use the existing Decide layout shortcut for options. Only the separate START-hold panel is deferred to #41. Preserve the highlighted table row through play, retries, reroll, return and history toggles.

### Seven keys and two auxiliary buttons

For a controller with seven keys, an analog turntable, START and SELECT, a player may explicitly assign Retry and/or Reroll to play keys. In that case, route that button only to the lane during Game and only to its command during Result after release and a fresh press. Only Key 1 through Key 7 qualify. Show "Result only" in the controller editor for such commands. Keep all result conflicts and all other conflicts, including keyboard rules. Existing valid profiles retain their behavior. For example bind Leave to START, Retry to SELECT and Reroll to Key 1. Keep Decide layout cycling on a separate button from Open and Leave. Verify conflicts, restart, lane holds across results and same-layout and RANDOM retry.
