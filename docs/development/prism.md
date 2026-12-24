# Prism design guide for native UI

Apply Prism when adding a native surface or changing its appearance or layout. Limit adoption to the area being designed. The [settings screen](../specs/settings.md) is the reference for a full page. Share the visual language across surfaces while keeping the layout appropriate to the task.

## Decide who owns the surface

| Surface | Apply Prism to | Preserve |
| --- | --- | --- |
| Native page | Navigation, values, context, notices and controls | The player's current selection and draft when moving between sections |
| Native dialog | Title, decision, focused action and a visible way back | The calling view and its focus on dismissal |
| Client overlay on a skin | The smallest readable panel containing the missing information or action | Skin artwork, text, colors, geometry, input conventions and animation |
| Gameplay | Client-owned prompts and status messages outside the reading area | Notes, lanes, judgment line, gauge semantics, BGA and timing cues |

Check the [client design](../client-design.md) and feature specification first. Complete the [skin inventory and client trace](skin-ownership.md) before choosing any native region in this table. A field supplied through a skin contract stays under the skin's control, even when C++ draws it. For example, populate an existing history field and repair any missing client binding. Only if the trace shows that the skin cannot present the history, consider a dismissible native history panel that leaves the selected song identifiable. Keep original assets read-only. Never recolor a skin or require authors to add Prism assets.

The settings page establishes the style. Existing surfaces can adopt it as they change. This guide does not change game rules, add controls or require a new skin or rendering backend.

## Color by role

Use the named sRGB values in [prism.hpp](../../src/prism.hpp). The header is the source of truth. Convert colors and apply opacity at the drawing boundary. When changing a role, update this table and the [contrast tests](../../tests/prism_test.cpp) together. Use these pairs on solid backgrounds. Check the final composite when an overlay is translucent.

| Role | Foreground | Background | Additional cue |
| --- | --- | --- | --- |
| Primary content | `text` #F5F4FF | `background` #10101D or `panel` #191927 | Heading weight or position |
| Secondary content | `secondary` #AAAAC3 | Background or panel | A label or unit |
| Keyboard or controller focus | `onFocus` #19132D | `focus` #A998FF | Chevron on a row or outline on a control |
| Current section | Text with a focus-colored marker | `section` #282344 | Leading bar and bold name |
| Key hint | Text | `keycap` #222233 | Key shape beside an action verb |
| Light controller key | Background | `lightKey` #D9D7EE | Lower row in the 1P diagram |
| Dark controller key | Text | `darkKey` #403F57 | Upper row in the 1P diagram |
| Pending change | Focus color | Panel | Explicit unsaved state |
| Conflict, warning or failure | `warning` #FFAB97 | Background or panel | Name the problem and recovery action |

Use `divider` #313144 for decorative separation. Give essential boundaries a stronger cue. Use at least 4.5:1 contrast for text and 3:1 for essential non-text cues against adjacent colors. Pair every state color with text, shape or position.

On a focus fill, use `onFocus` for all text, units and icons. A selected keycap can invert that pair. Keep warning and pending text on a separate panel. For example, if two bindings conflict, name both actions in the header and leave the focused row readable. In the controller diagram, replace the selected key fill with `focus` and draw its outline against the surrounding panel. A lavender outline directly on a light key has too little contrast.

The seven bars and spectrum lines evoke seven keys and musical tone. Use the ordered `spectrum` array from the header, sparingly, on spacious surfaces. Keep it static. Omit decorative marks from compact notices and gameplay. Reserve attention for the active control.

## Layout and interaction

- Start with a 960 × 540 reference canvas for full pages. At that size use a 28-unit page title, 16–17-unit row labels, 14–15-unit help, and a 40-unit row pitch as starting points. Use system sans fonts and allow for fallback metrics. Align action labels to the left and comparable values to the right.
- For editors, put navigation on the left, choices in the middle and a preview or explanation on the right. The preview mirrors the focused draft value. Keep one input focus. A short confirmation can use a single column.
- Keep actions in stable positions. Show current bindings for remappable actions and fixed recovery keys where they apply. During capture, show what input is expected and how to stop. Distinguish a highlighted option from an applied choice.
- Show the consequence of a destructive action. After a failed save, preserve the draft, identify the failure and keep a way to cancel or retry. Reserve separate space for simultaneous notices and action hints.
- Scale full pages proportionally to the available output. Keep circles round, bound long labels, and leave room for values and notices. Prefer wrapping or shorter labels before squeezing text. Give native overlays their own readable backing and stay clear of gameplay targets.
- Keep visual effects independent of input, judgment and audio timing. A static menu can redraw on input and exposure. Avoid repeated layout and resource creation in a per-frame play loop.

## Review a change

1. Identify the native region, the adjacent skin-owned region and the source of each displayed value. Describe any intentional departure from the reference.
2. Check focus, pending changes, cancel, recovery, long labels and overlapping notices where applicable. Verify without relying on color alone. For a dialog, check the return focus. For an overlay, check bright and dark content behind it.
3. Follow the [desktop isolation rules](../../AGENTS.md#mandatory-desktop-protection) and [testing policy](testing.md). Inspect the 960 × 540 reference view and the 2560 × 1440 target when applicable. Include a different aspect ratio for scaled layouts. Check geometry independently of font rasterization. A screenshot cannot establish [144 Hz performance](https://github.com/izu-san/septone/issues/54).
4. Record the states, output sizes, checks and remaining gaps in the PR. Keep private assets and identifying captures local.
