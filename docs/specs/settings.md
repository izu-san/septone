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

Default to visible BGA and 100% volume. Lane layout is a song option outside settings. Keep the existing Decide shortcut until the Luxe_Flat START-hold options flow (#41). Each new Decide starts at NORMAL. Retry and reroll preserve the chosen mode. Retry restores configured visibility. Scale fresh BGM and keysound PCM once before any attempts. Zero mutes while playback continues. Display settings, controllers and the audio probe are outside this feature.

## Local profile

Use `$XDG_CONFIG_HOME/septone/settings.conf` with an absolute base, falling back to `$HOME/.config` with an absolute home. Missing files use defaults without writing. Invalid, unreadable or symlink files and unresolved paths use defaults with a visible warning to repair settings.conf and restart. F10 refuses to write or apply and keeps the draft and warning visible and Escape remains available.

Load and Apply share all validation. Allow at most 512 ASCII bytes of whitespace-separated unsigned decimal tokens with optional leading zeros. Require exactly 23 tokens independent of display order.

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

Use the approved Prism mockup in the existing dedicated settings view. Draw a deep indigo background (#10101D), lavender focus (#A998FF) with a chevron, seven slanted logo bars and seven static spectrum curves. At 960 by 540 provide three columns for categories, current values with row count and a contextual diagram with help. Keep fixed key hints at the bottom. Show unsaved changes, profile and capture errors and conflicting action names without hiding controls.

For Play keys show the 1P turntable on the left and seven staggered buttons with the current draft bindings. Outline the selected control and highlight its matching row. This illustrates physical positions, independent of song layout or connected devices. Use a keycap for other keyboard actions and show the current level or BGA state for media. Keep bindings, focus handling, file format, skin rendering and gameplay unchanged. Check diagram focus, navigation and rebinding using isolated SDL dummy captures, including long labels and simultaneous errors.

At design size place the header above y=67, footer from y=480 and column dividers at x=210 and 544. Use #191927 panels, #F5F4FF text, #AAAAC3 secondary text and lavender with a chevron for focus. The 1P diagram occupies (567,137) to (926,318), with scratch centered at (641,223), odd keys below even keys, and a static spectrum below the help text. Use system sans fonts with bounded widths. Fit the frame proportionally with opaque indigo margins. Verify geometry independently of font rasterization.

The diagram has no independent focus. It mirrors the selected row and draft values, including after reset or cancel. During capture use "..." on the key and show the request in the help area. Compact labels use the existing US names (Esc, Bksp, Enter, Space and direction names), fitting each cap. Reserve the header center for two single-line notices in coral (#FFAB97), shrinking to fit. Name the first conflicting pair in profile order and show the current error or profile warning beneath it. Transient capture errors take priority over the profile warning. Indicate pending changes separately on the right. Show when Apply is blocked. Keep the diagram static and independent of skin assets, hardware state and chart mapping.
