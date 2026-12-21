# Today and calendar

## The Today workspace

Today answers three questions: what is happening now, what comes next, and what deserves your attention. It refreshes automatically and has a **Refresh** button.

### Metric tiles

| Tile | Meaning |
| --- | --- |
| **Now** | The scheduled entry (with a valid start and positive duration) covering the current time, unless it was deferred for the day. Shows "No current entry." otherwise. |
| **Next** | The earliest future entry in the next seven days. Deferred entries are skipped. |
| **Usable time remaining** | Minutes left until midnight minus the time already scheduled today from now on (overlapping entries are merged). With no entries it assumes the rest of the day is free. It needs an open workspace. |
| **Due soon** | Number of responsibilities with a due date from today through the next seven days. Needs an open workspace. |

### Cards

- **Right now** repeats the current and next entry in sentence form.
- **Plan realism** is a simple load check, explicitly *not* an optimizer result. It computes scheduled minutes ahead divided by remaining minutes today:
  - more than the remaining time: "Overloaded: the remaining schedule is longer than the time left today";
  - 80% or more: "Tight: most of the remaining time is scheduled";
  - otherwise: "Realistic: there is slack in the remaining day";
  - no entries: nothing to assess.
- **Due soon** lists responsibilities due within seven days ("- due today" for today). It is hidden when empty.
- **Workload distribution** shows planned minutes per responsibility over the next seven days (the eight largest), as a bar chart. Only entries of kind "planned session" with a positive duration are summed.
- **Recommended next action** comes from the decision engine, not from the next calendar row or the nearest due date:
  - it ranks open responsibilities that have a recorded effort estimate, compares "start now" against "do nothing", and reports its own rationale;
  - **Alternatives** lists up to four other ranked options;
  - **Threatened if this overruns** lists responsibilities with the least slack before their deadline;
  - **Start** begins a real session for the recommendation and **Defer** postpones the next entry for the rest of the day without changing the plan;
  - **Start** is disabled when the workspace is read-only, when nothing startable is recommended, or when the recommendation is a calendar event, an all-day entry or an already-recorded session. The tooltip says why;
  - while a session runs, the button becomes **Finish** and Defer is disabled, because a running session cannot be deferred.

If the engine has no comparison to offer, the card falls back to the current entry, then the next entry, then the nearest due responsibility, and shows the engine's status text.

## Sessions

The **Sessions** card keeps two lists strictly apart:

- **Planned allocations** - what the plan intends for the next seven days.
- **Recorded history** - what actually happened, with outcome, minutes and progress.

Below them, **Duration accuracy (planned vs recorded, last 30 days)** compares planned and recorded minutes per responsibility.

Select a row, then use the buttons:

| Button | Behavior |
| --- | --- |
| **Start** | Starts the selected planned session. Requires a writable workspace, a selected entry, an unlocked entry and no running session. |
| **Pause** | While a session runs, asks for progress (%) and records the elapsed time and progress, ending the session as paused so it can be resumed. |
| **Extend** | Adds minutes (1-600) to the selected planned entry. |
| **Edit duration** | Sets the planned minutes (1-1440) of the selected entry. |
| **Split remaining** | Shortens the entry to the first part you choose and creates a second planned entry directly after it for the remainder. An entry shorter than two minutes cannot be split, and a locked entry must be unlocked first. |
| **Move** | Changes the date and start time of the selected planned entry. |
| **Lock** / **Unlock** | Protects an entry from moves, resizes and edits. |
| **Edit recorded** | Corrects the duration and progress of a recorded session. |
| **Request revised plan...** | Asks how many extra minutes the session needs, previews a repaired plan, and lets you tick which proposed moves/additions to apply. Nothing is written before you confirm, and the chosen subset is validated again. |

Every action that changes data is disabled with an explanatory tooltip when the workspace is read-only.

## Reminders and follow-ups

The **Reminders** card manages two kinds of items.

### Reminders

- The list shows reminders in the next seven days.
- Actions: **Snooze** (10 minutes, 30 minutes, 1 hour or 1 day), **Mark complete**, **Open responsibility**, and **Mute**/**Unmute** for the related responsibility.
- **Add reminder** creates one for a chosen responsibility at a chosen date and time.
- Reminders are delivered only while Equilorien is running, as system-tray notifications. Nothing runs in the background after you quit.
- Quiet hours suppress delivery: a reminder stays pending and is delivered after quiet hours end. Quiet hours include the start time and exclude the end time, work across midnight (for example 22:00-07:00), and are off when start equals end.
- Configure quiet hours in **Settings > Reminders**.

### Follow-ups

Follow-ups survive restarts until you dismiss or complete them. The list shows state, recurrence and an "overdue" marker. Actions:

- **Acknowledge** - mark that you have seen it.
- **Dismiss** - close it without completing it.
- **Complete** - mark it done.
- **Reschedule** - move the due time to in one hour, tomorrow at 09:00, or in one week, returning it to pending.
- **Add follow-up** - create one for a responsibility, due at a date and time, one-off or repeating daily, weekly or monthly with an interval of 1-52.

## Calendar

### Views

Use the view selector in the header:

1. **Day**, **Two days**, **Three days**, **Workweek**, **Week** - the time grid.
2. **Month** - a month calendar plus a summary.
3. **Year** - a table of entries and scheduled time per month.
4. **Timeline** - a sorted table with date, time, title, kind, duration and overlap.
5. **Agenda** - the same table plus Lock entry and Occurrences actions.
6. **Workload** - entries, planned minutes and recorded minutes per day.
7. **Academic calendar** - upcoming assessments with course, due date, status and recorded score where stored.
8. **Multi-person availability** - a heatmap of shared availability, Monday to Sunday, 08:00-22:00. Darker means more shared availability; cells nothing is known about stay neutral.

The **Week** view also fills the workload table. Previous and next buttons (`‹`, `›`) shift the period; **Today** returns to the current date.

### Filtering and overlaps

- **Search scheduled entries** filters by title or kind.
- The kind filter limits the list to calendar events, planned sessions or recorded sessions.
- The hint under the filters reports the period, the number of visible entries, and whether any entries overlap. Two timed entries on the same date overlap when their intervals intersect. The Agenda and Timeline tables mark such rows as **Overlap**.

### Working with entries

- In the grid, drag an entry to move it to another day or time, or drag its bottom edge to resize it (minimum 5 minutes). Locked entries cannot be dragged.
- With the grid focused, arrow keys move the focused day and time by 30 minutes; Page Up and Page Down jump two hours; `Home` or `T` jumps to today.
- Double-click an Agenda entry to lock or unlock it. **Lock entry** works from Agenda and Timeline selections and requires a writable workspace.
- Locked entries are drawn with a dashed border and a `[locked]` label, and cannot be moved, resized or edited.

### Recurring occurrences

Select a calendar event in Agenda or Timeline and press **Occurrences...**:

- If the event has no recurrence series yet, choose daily, weekly, monthly or yearly and an interval (1-52), then **Create series**.
- If it has one, the dialog lists occurrences in a range around the entry. Select one and **Exclude** it, **Move...** it to another date, or **Restore** an excluded or moved occurrence.

The series belongs to the event; exceptions are part of the rule, not duplicated rows.

### Copy and paste

In Agenda or Timeline:

- `Ctrl+C` copies the selected entries. Each copied item is its title and duration (at least 5 minutes).
- `Ctrl+V` pastes them as plain calendar events, starting at the focused date and time of the time grid and stacking each after the previous one. Pasting requires a writable workspace.
- Focus follows the grid, so open one of the grid views and click the target slot before pasting.

Copying in other views reports "Open the agenda or timeline view to copy entries."

### Undo and redo

Most calendar and session changes are recorded on the undo stack. Use `Ctrl+Z` and `Ctrl+Shift+Z`, or the Edit menu, which names the action being undone or redone.
