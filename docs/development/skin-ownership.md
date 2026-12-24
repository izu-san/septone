# Check skin ownership before designing UI

For each affected screen, record the following in the issue or linked specification. Include changes to existing controls, bindings and data supplied to a skin. For a standalone page, check where the player already performs the task, including on adjacent screens.

1. **Inventory the original.** Identify the unmodified skin, layout and relevant parts. For each player action or displayed fact, list controls, action IDs, text and number references, destinations, conditions and timers. Include keyboard, controller and pointer paths where supported. Check alternatives such as modifier panels, populated and empty data, opening animations, settled frames and dismissal. Record which states you inspected and when.
2. **Trace each path.** Follow input through dispatch to state, then through the skin binding to visible output. Include save and reload where applicable. Cite source locations and distinguish observed behavior from inference. Mark inapplicable steps and unknowns. A declaration alone does not prove a working control. A blank frame does not prove a missing field.
3. **Decide per need.** Reuse existing controls and fields. Repair missing dispatch, data, timing or rendering in the client. Investigate uncertain behavior before claiming a gap. For each genuinely uncovered need, explain why the skin cannot serve it, including for client-only settings, errors and recovery. Specify the smallest native addition, when it appears and disappears, and how it preserves skin visibility, input and focus. Never change external assets.
4. **Resolve conflicts.** Identify specifications and tests that prescribe duplicate UI. As each surface is fixed, update those requirements and assertions together to protect the intended behavior and exclude duplicates. Follow the [testing policy](testing.md#ui-regression-evidence).

## Example review decisions

| Proposed change | Evidence to check | Decision |
| --- | --- | --- |
| Add a second target list to selection | Hold START through the panel animation and trace the current and neighboring targets. Check selection input separately from the labels. | Reject a parallel list. Wire missing actions and values. Assess any bot-specific editor separately. |
| Repeat the rival summary on Result | Trace name, EX target and difference after the fade. | Reject repeated fields even if another part of the summary is missing. |
| Report a failed local score write | Check whether the skin communicates the failure and recovery. Suppressed best-score indicators alone leave the cause unclear. | Allow a scoped notice if uncovered. Verify it is absent on success and clears on recovery or exit. |
