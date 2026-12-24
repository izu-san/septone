# Behavior specifications

Use a descriptive filename such as `judgment-boundaries.md`. Maintain one current definition for each behavior. Link existing design documents and issues instead of duplicating their requirements.

Include the goal and exclusions, inputs and units, observable outputs, boundaries, failure behavior and acceptance checks. For compatibility, identify the upstream revision and reference cases. Mark unresolved questions explicitly.

For UI changes, include or link the [skin inventory, client trace and ownership decisions](../development/skin-ownership.md). Specify both the intended interaction and which duplicate controls or readouts must be absent, including during transitions.

Example acceptance scenario for retry:

- **Given** a song started with a randomized lane layout,
- **when** the player retries the same attempt,
- **then** each source lane maps to the same destination as before the retry.

Verify the mapping itself. A matching seed alone does not establish the outcome.
