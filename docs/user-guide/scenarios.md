# Scenarios

Scenarios let you explore an alternative plan without touching the real one. The page states the safety rule up front: **scenarios are isolated from the real plan, and applying one is an explicit, confirmed action.**

## Layout

- A scenario list on the left.
- On the right: the baseline plan (the open workspace), the selected scenario, a side-by-side comparison, and a consequences table.
- A toolbar: **Create**, **Duplicate**, **Rename**, **Add change...**, **Guided scenario...**, **Edit change...**, **Reset**, **Export report...**, **Compare**, **Apply**, **Discard**.

With no scenarios the list shows an empty state that changes depending on whether a workspace is open.

## Creating and organizing

| Action | Behavior |
| --- | --- |
| **Create** | Prompts for a name (default "New scenario"). Needs a writable workspace. |
| **Duplicate** | Copies the selected scenario and its changes. |
| **Rename** | Renames the selected scenario. |
| **Discard** | Deletes the selected scenario and its changes, after confirmation. |
| **Reset** | Removes every stored change and returns the scenario to the baseline, after confirmation. |
| **Export report...** | Writes a readable text report of the scenario. Works without write access. |

## Adding changes

There are two ways to build a scenario.

### Add change...

1. Choose an entity kind: **Responsibility**, **Course** or **Assessment**.
2. Choose the entity from those that exist in the workspace.
3. Choose a field from the changeable fields defined for that kind.
4. Enter the new value. Fields with a fixed set of choices show a list; numeric, date, boolean and text fields get a typed editor.

The old value is captured by the workspace from its current state; you never supply it.

### Guided scenario...

1. Pick a template (for example a change around a deadline or a grade).
2. Pick the entity.
3. Fill in the template's fields, which have typed editors and sensible defaults.
4. The template's description explains what it changes.

If no template is available in the build, the page says so.

### Edit change...

Select a scenario with changes, choose one change from the list, and enter a new value for it. The old value is preserved.

## Comparing

Choose what to compare against: **Baseline plan** or another scenario. The comparison table shows:

- stored change rows, one per entity field, with the old and new values;
- outcome dimensions computed from the effective values, each tagged with how it was derived:
  - **direct** - a stored change,
  - **propagated** - a consequence through a real relationship,
  - **inferred** - an effect the model derives,
  - **unavailable** - the information needed to compare it is missing.

Against the baseline, every stored change is listed together with the computed outcome dimensions. Against another scenario, only rows that actually differ are listed, treating an absent change as the baseline value. The note under the table counts field differences and outcome dimensions.

## Show consequences

For the selected scenario, this lists every classified consequence:

| Column | Content |
| --- | --- |
| Kind | direct, propagated, inferred or unavailable |
| Entity | entity kind and shortened id |
| Field | the affected field |
| Old / New | values before and after |
| Explanation | why the consequence follows |

Direct changes, propagated consequences, inferred effects and unavailable information are kept separate so a consequence is never presented as if it were a stored change.

## Applying and rolling back

**Apply**:

1. Validates the scenario first without writing anything. If the baseline changed since the scenario was built, validation fails with a conflict message and nothing is committed.
2. Asks you to confirm: "Apply N change(s) from *name* to the real plan?"
3. Commits the change set. The scenario is marked applied and **Apply** is disabled afterwards.

Rolling back:

- The apply is recorded on the undo stack, so **Undo** (`Ctrl+Z`) reverts it while it is still the most recent action. The Edit menu names the action.
- Reset and Discard affect the scenario's stored changes, not changes already applied to the real plan.

## What stays available read-only

With a read-only workspace, actions that would modify anything are disabled (create, duplicate, rename, add/edit change, reset, apply, discard), and their tooltips explain that an open workspace adapter is required. Export, compare and show consequences remain usable for a selected scenario.
