# Player settings (#37)

## Selection and capture

F2 opens a draft over the current selection, including folders and history. The selection stays frozen. Up and Down browse, Enter edits or cycles, F5 restores draft defaults, Escape discards and F10 applies and closes. Save errors leave the draft open. The editor always uses these fixed controls.

During capture F2 aborts and focus loss ends capture. Bind physical US letters, top-row digits, arrows, Enter, Backspace, Escape or Space. Ignore modifier state and logical layout. Other keys including modifiers alone, F5 and F10 show an error. Both Enter keys share one binding. Only movement repeats, following a fresh press in the same view. Reset movement on release, focus loss or a modal transition.

| Context | Default bindings |
| --- | --- |
| Selection | Up/Down move, Enter opens, Backspace goes up, H shows history |
| Decide | Right cycles layout, Enter starts, Escape leaves |
| Game | Z S X D C F V play keys 1–7, A scratches, B toggles BGA, R retries, N rerolls, Escape leaves |
| Results | S retries a failed save, R retries play, N rerolls, Escape leaves |

Open and start share a binding. Leave, retry and reroll each share one binding across their contexts. Only actions in the same context conflict. Name the conflicting pair and refuse F10 until the player completes the swap manually. Derive prompts from the active map. Ignore repeated lane presses, release held lanes on focus loss and start retries with no held lanes.

Default to NORMAL layout, visible BGA and 100% volume. Layout changes during confirmation last for the session. Retry restores configured visibility. Scale fresh BGM and keysound PCM once before any attempts. Zero mutes while playback continues. Controllers and the audio probe are outside this feature.

## Local profile

Use `$XDG_CONFIG_HOME/septone/settings.conf` with an absolute base, falling back to `$HOME/.config` with an absolute home. Missing files use defaults without writing. Invalid, unreadable or symlink files and unresolved paths use defaults with a warning and block saving until repair and restart.

Load and Apply share all validation. Allow at most 512 ASCII bytes of whitespace-separated unsigned decimal tokens with optional leading zeros. Require exactly version 1, SDL3 scancodes in editor order, layout (0 NORMAL, 1 MIRROR, 2 RANDOM), BGA visibility (0 or 1) and volume (0 to 100 in steps of 10).

Create missing directories with the process umask. Respect read-only files and directories. Write a private sibling with mkstemp, check write, sync and close, then atomically rename before publishing. On failure remove the temporary file and retain the old profile and active settings. Replacement publishes a new private inode (0600 subject to umask). Existing hard links keep the old contents. Concurrent writers are unsupported and the last save may win. No crash durability guarantee.

## Verification

Exercise temporary profile round trips and failures, modal transitions and conflicts, selection row preservation, restored controls and prompts, held keys, retries and focus loss. Exercise real assets only in isolation.
