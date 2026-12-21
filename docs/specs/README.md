# Behavior specifications

Use a descriptive filename such as `judgment-boundaries.md`. Maintain one current definition for each behavior. Link existing design documents and issues instead of duplicating their requirements.

Include the goal and exclusions, inputs and units, observable outputs, boundaries, failure behavior and acceptance checks. For compatibility, identify the upstream revision and reference cases. Mark unresolved questions explicitly.

Example acceptance scenario for retry:

- **Given** a song started with a randomized lane layout,
- **when** the player retries the same attempt,
- **then** each source lane maps to the same destination as before the retry.

Verify the mapping itself. A matching seed alone does not establish the outcome.
