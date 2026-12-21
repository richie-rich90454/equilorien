# Insights and settings

## Insights

The Insights workspace asks how accurate your estimates are and what the model would change. Its banner separates the two: **duration accuracy comes from recorded sessions; calibration proposals and the workload chart are model-based estimates.**

### Calibration proposals

The table lists proposals with their **Proposal**, **Detail**, **Kind** and **State**. Select a row, then:

| Action | Enabled when | Effect |
| --- | --- | --- |
| **Accept** | Open proposal (state submitted, modified or proposed) and a writable workspace | Accepts the proposed correction. Future estimates change; recorded history is never rewritten. |
| **Reject** | Same | Declines the proposal. |
| **Modify** | Same | Asks for a multiplier (0.01-10) and stores the adjusted proposal. |
| **Reset** | Decided proposal (accepted, rejected or modified) | Clears the decision. |

A proposal is a suggestion: for example, that your comparable tasks took longer than estimated. Nothing is applied to your history.

### Metric tiles and workload chart

Three tiles - **Duration accuracy**, **Calibration** and **Workload** - and the workload bar chart are present, but in the current build they are not populated: the tiles show "Needs recorded sessions.", "Needs recorded sessions and estimates." and "Needs a plan with estimated durations.", and the chart is empty. They become useful only once the corresponding data and model output are wired in. The Today workspace's duration-accuracy chart and the Calendar's workload tables are the populated views today.

## Settings

Settings has tabs for Appearance, Workspace, Shortcuts, Reminders, Backups, Import & export, Diagnostics (when built with the backend) and About.

### Appearance

- **Theme**: Light or Dark.
- **Density**: Comfortable or Compact.
- **Language**: English, 简体中文 (`zh-Hans`) or Deutsch (`de`).

Translations load from a `translations` folder next to the application (or from built-in resources). Missing catalogs fall back to English, and the page tells you when that happens. Some already-open views keep their current text until reopened. Changing language also changes date/number formatting and text direction for languages that read right-to-left, but never reorders stored data.

### Workspace

- Shows the open database's location, or the remembered one marked "(not open)".
- **Choose...** opens or creates another workspace with a file dialog.
- A note explains that portable mode keeps settings, logs, cache and backups beside the application while the database location remains your choice.
- **Keep running in the system tray when the window is closed** is available only when the desktop has a system tray. Without one, closing the window quits. Quitting from the tray menu always exits completely.

### Shortcuts

Six shortcuts can be rebound, each with a **Reset** button:

| Action | Default |
| --- | --- |
| Open command palette | `Ctrl+K` |
| Refresh current workspace | `F5` |
| Toggle light or dark theme | `Ctrl+Shift+T` |
| Undo | `Ctrl+Z` |
| Redo | `Ctrl+Shift+Z` |
| Quit Equilorien | `Ctrl+Q` |

Clear a field to disable that shortcut. Fixed shortcuts: `Ctrl+1` ... `Ctrl+9` switch workspaces, and in the calendar grid the arrow keys move, Page Up/Down jump, and `Home` or `T` go to today. `Ctrl+O` opens a workspace.

The command palette (`Ctrl+K`) lists every workspace, plus toggle theme, refresh and quit.

### Reminders

- **Do not deliver reminders during quiet hours**, with start and end times. The setting is stored in the workspace; start is inclusive, end exclusive, and a window like 22:00-07:00 crosses midnight correctly.
- A note repeats that reminders are in-app only and stop when Equilorien exits.
- Per-responsibility reminder preferences are in the **Reminders** panel on the Today workspace.

### Backups

See [getting-started.md](getting-started.md#backups-and-restore) for the full workflow: back up now, restore to a new location, verify a backup, automatic backup on open with retention, and the list of backups.

### Import & export

**Record import (CSV)**

1. Choose a record kind: Responsibility, Participant, Availability, Grade record, Assessment, Calendar entry, Resource or Historical session.
2. Choose a CSV file and press **Load preview**.
3. Review the preview table (row, values, issues, duplicate) and the summary (rows, invalid, duplicates).
4. Adjust the column mapping if needed. It is filled automatically by matching target field names to source headers.
5. Choose a duplicate policy (Skip, Keep, or Replace - Replace needs an identity match this workspace does not expose for every record kind) and a missing-value policy (Omit, Empty or Literal).
6. **Apply import** is enabled only when there are rows and no invalid ones. The import receives an id.

Applied imports are listed at the bottom; select one and **Revert import** to undo that batch. **Export current records...** writes the selected kind to a CSV file.

**External calendar import**

**Import calendar file...** accepts `.ics` and `.csv`, parses the file on a worker thread with a progress bar and **Cancel**, and only writes it afterwards. It requires a writable workspace.

- ICS: every event with a resolved start time becomes a calendar event (external UID and source file are kept). Events without a start time are skipped, and the app reports "No dated events were found in that file." if nothing was added.
- CSV: the header must contain a title column (`title`, `summary` or `name`) and a start-date column (`date`, `start date` or `startdate`). Recognized columns also include start/end time, end date, location, notes/description and UID. Missing time means midnight and a missing end means one hour; the app says "The CSV needs a title and a start date column." when required headers are absent.

This import adds events; it does not reconcile duplicates by UID. Use the command-line `import-ics` when you need identity-based reconciliation.

### Diagnostics

Available when built with the backend. The diagnostic report collects application, database, migration, solver and import events. Before anything is written, responsibility titles, calendar contents, contact data, grades and attachment paths are redacted. **Review and export diagnostics...** shows the report first; you can save it as text. Review it before sharing.

### About

Product name and description, the application version, the Qt version it runs on and was built with, and the reminder that no data is shown unless a workspace provides it.

## Privacy

Equilorien is local-first:

- No account, subscription, internet connection, remote server or language model is required for the core application.
- No telemetry is sent. Diagnostic reports are written only when you ask, and are redacted first.
- OCR for timetable images runs locally; the image is never uploaded.
- Imported availability is stored as private.
- Backups and exports are ordinary local files that you control.

## Keyboard reference

| Shortcut | Action |
| --- | --- |
| `Ctrl+O` | Open or create workspace |
| `Ctrl+K` | Command palette |
| `Ctrl+1` ... `Ctrl+9` | Switch workspace |
| `F5` | Refresh current workspace |
| `Ctrl+Shift+T` | Toggle theme |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / redo |
| `Ctrl+Q` | Quit |
| Arrows, Page Up/Down | Move in the calendar grid |
| `Home` / `T` | Today in the calendar grid |
| `Ctrl+C` / `Ctrl+V` | Copy / paste calendar entries (Agenda or Timeline) |
