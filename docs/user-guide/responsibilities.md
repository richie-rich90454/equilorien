# Responsibilities

The Responsibilities workspace is the master list of everything you are responsible for. It combines a quick-capture inbox, a profile-driven editor, filtering and bulk editing.

## The list

Columns are **Title**, **Category**, **Status**, **Due**, **Urgency** and **Importance**.

- A missing category is shown as "Uncategorized"; a missing status as "Not started".
- Missing due dates, urgency and importance are shown as "Not available" rather than as zero.
- Urgency and importance are displayed as whole numbers when recorded.

Above the list:

- **Search responsibilities** filters every column as you type.
- **Category** and **Status** filters are built from the values that actually exist in the workspace.
- **Sort order**: due date, title, category or importance (descending).
- **View mode**: list, table or tree. Table and tree allow clicking column headers to sort, and sorting follows your language's collation.
- Double-click a row to open it in the editor. Multi-select with the usual modifier keys.

Empty states distinguish three cases: no workspace open, no matches for the current filter, and no responsibilities at all.

## Quick capture

Type a line in the capture box and press **Capture** (or Enter):

```
Chemistry test #academics due:2026-02-01 !high
```

Recognized tokens:

| Token | Meaning |
| --- | --- |
| `#name` | Category |
| `due:YYYY-MM-DD` | Due date (stored as a hard deadline at the end of that day) |
| `!high`, `!medium`, `!low` | Priority |

Feedback under the box updates as you type: which fields were recognized and what the remaining title will be.

Two things are worth knowing:

- The whole remaining text becomes the title. If no token is recognized, the entire line is the title.
- `!high` is recognized and shown, but priority is **not** one of the saved fields yet; the feedback says so explicitly. Only the title, category and due date are stored by capture.

Capture requires an open, writable workspace and a non-empty title.

## The responsibility editor

**New responsibility** opens a dialog that adapts to the selected responsibility type.

1. **Type** - every built-in preset and custom type in the registry, with **New type...** next to it.
2. **Title**, **Status** (Not started, In progress, Blocked, Done) and an optional **Due** date.
3. The rest of the form is generated from the type's profile, grouped into collapsible sections. Field widgets depend on the field's declared kind:
   - text and long text,
   - integer and duration (minutes),
   - decimal, percentage and percentage points,
   - date and date-time,
   - boolean checkboxes,
   - enumerations and ordinals,
   - references and lists as text.

Required fields are labeled "(required)". Defaults are pre-filled. Switching type keeps the values you already entered. **Save** is disabled without a writable workspace or when the registry is unavailable, and refuses to save until the title is present and every required field has a value or a default.

In a read-only workspace you can open the editor and inspect it, but saving is unavailable and a banner says so.

### Custom responsibility types

**New type...** composes a custom type from a built-in preset:

- Pick the preset it inherits from, give it a display name and a category.
- Edit the field table: id, label, type, required and default. Add or remove rows.
- Adjust behavior: completion threshold, threshold bonus, minimum chunk minutes, maximum sessions per day, reminder lead times, decision metrics and model parameters (`key=value` lines).

Every save appends a new version of the type. Responsibilities created earlier keep the version they were created with, so changing a type never silently reinterprets existing data. The confirmation shows the assigned version number.

## Bulk edit

Select one or more rows, then press **Bulk edit (N)**.

- Choose a new **Status** and/or **Category**; "Leave unchanged" keeps a field as it is.
- **Apply** is disabled when the workspace is read-only or nothing is selected.
- Updating is applied row by row. The result reports either "Updated N responsibilities." or how many updates failed and the first error message.

## Dependencies

Dependencies are part of Equilorien's models rather than a free-form field you edit by hand in this workspace:

- Responsibility profiles bind dependency models such as submission gates, review gates, participant dependencies and personal resource dependencies. Decision metrics include dependency impact.
- The scheduling and plan-repair pipeline respects the constraints of a plan, and the revised-plan preview shows the moves and additions a repair proposes.
- Scenario consequences are classified through an entity dependency graph, which is why a change can be reported as propagated rather than direct.

What is **not** available in the desktop interface today is a control for linking two responsibilities as dependent on each other. If you need that relationship, it is currently expressed only through the type's profile and the planning models, not through the Responsibilities page.
