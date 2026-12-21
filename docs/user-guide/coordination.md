# Coordination

Coordination covers shared availability, meetings, tutoring, club groups and rooms. The page's banner sets the tone: **it uses recorded availability and explicit allocations, and empty panels mean no data, not a guess.**

The toolbar has **Add participant**, **Import availability text** and, in builds with interoperability support, **From timetable image...**. Errors appear in a line under the toolbar.

Seven tabs: Participants, Availability, Meetings, Tutor matching, Club groups, Rooms, Fairness.

## Participants

The table lists **Name**, **Role**, **Skills**, **Commitments** and **Max sessions** (or "default"). Select a participant to enable these actions:

- **Add participant** - asks for a name and a time zone (default `UTC`).
- **Add skill...** - subject or skill, plus proficiency 1-5.
- **Add role...** - a role name.
- **Add commitment...** - a description, weekday, start and end time (`HH:mm`), and whether it can move if its owner approves.
- **Tutoring preference...** - maximum weekly sessions, preferred subject, and comma-separated interests.

## Availability

A weekly heatmap, Monday to Sunday, 08:00-22:00. Darker cells mean more shared availability among participants with recorded data; cells with no data stay neutral. "Lighter is less available, stronger is more available."

### Import availability text

Select a participant, press **Import availability text**, and paste lines such as:

```
Monday: 16:00-18:00 available
```

The text is parsed against the current week (starting Monday) and stored in the participant's time zone as private windows with the source "pasted-message". If nothing can be read, the page says so and nothing is stored.

### Import from a timetable image

Available only in builds with interoperability support:

1. Press **From timetable image...** with a participant selected.
2. Either paste OCR text into the field, or press **Load image...** and let a local OCR engine read it.
3. OCR choices: an external OCR executable with arguments (default `{image} stdout`), or the built-in Windows OCR on Windows. OCR always runs locally; the image is never uploaded. The OCR runs in the background with a progress bar and a **Stop OCR** button.
4. Review the OCR text, then press **Recognize**. Day headers and time rows are detected and each entry becomes a candidate row (day, start, end, title, ambiguity flags, state).
5. Review every candidate: **Confirm** or **Reject** the selected row, or edit day, start, end and title and press **Apply edits** (an edited row goes back to proposed and must be confirmed again).
6. **Use confirmed entries** imports only confirmed entries as unavailable time windows.

Nothing is imported until you confirm it. If the OCR engine is missing, the dialog says so and offers to paste the text instead.

## Meetings

Set a title, duration (30, 45, 60, 90 or 120 minutes), a scheduling **mode**, a quorum, and a date range, then press **Find times**.

Modes:

- **All required** - everyone must attend.
- **Quorum** - at least the chosen number (0 means all).
- **Least disruptive** - prefers slots that disturb existing commitments least.
- **Fair** - spreads the inconvenience using recorded burden.
- **Urgent** - favors the earliest workable slot.

The options table lists each option with its score, time range, attendees, and either conflict reasons or "Needs negotiation". Select an option and press **Add to calendar** to create a calendar event. The attending burden is then recorded so the next fair search rotates inconvenient times instead of repeating the same assignee.

The search uses stored availability only: unknown availability is never treated as free. When nothing is found, the page says that this is not proof that no time exists.

## Tutor matching

1. Select a participant in the Participants tab to act as the student, then **Add request...**: subject, preferred minutes and minimum minutes.
2. Set the search range and granularity (15, 30 or 60 minutes).
3. Press **Find matches**.

The matches table shows tutor, student, subject, time, minutes, score, reasons and alternatives. The explanation reports the solver status, what the matching cost proves or only bounds, and any unmatched requests.

From a match you can **Apply match** (stores the assignment and records the burden), or select an existing assignment to **Cancel assignment**, view **Reschedule options**, and **Apply reschedule**. The assignments table lists tutor, student, subject, time, minutes and state.

The engine uses stored skills, requests and availability. A missing skill is never assumed.

## Club groups

Configure the minimum (default 3), preferred (4) and maximum (5) group size, whether a leader is required, whether members must share availability, required leader skills, and a date range. Press **Form groups**.

The proposal table lists each group's members, leader, whether an existing grouping was preserved, and an explanation. Warnings and unassigned members appear below.

**Apply groups** replaces the stored grouping after a confirmation. Apply is disabled when there is no proposal or the workspace is read-only.

## Rooms

- **Add room...** - name, kind (default `room`), capacity, location, features, setup minutes.
- **Add availability...** - select a room, then a date-time range.
- The rooms table shows name, kind, capacity, location, features, setup minutes, availability windows and bookings.
- **Add request...** in the room requests table: start, minutes (15-600), attendees, required features and location.
- **Allocate rooms** evaluates the requests against stored rooms and windows. The options table lists room, reserved time, minutes and reasons; the explanation adds status, unassigned requests and existing conflicts.
- Select options and **Book selected** to commit them in one transaction.

## Fairness

This tab collects the honesty views:

- Accumulated declared burden per participant, from stored observations. "No declared burden has been recorded yet." when empty.
- Stored coordination conflicts: overlapping room bookings, double-booked tutoring assignments, and commitments that overlap each other.
- A list of coordination notes from the workspace.

Fairness is a model-based estimate, and the page labels it that way.

## Read-only workspaces

Editing actions across every tab are disabled when the workspace is read-only, with tooltips saying that an open, writable workspace is required. Searching, comparing and viewing remain available.
