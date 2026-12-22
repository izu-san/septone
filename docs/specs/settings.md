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
