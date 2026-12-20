# Hardware-dependent validation procedures

Status: **unverified**. Nothing in this document has been executed on physical
hardware by the automated suite. Each procedure is written so a person can run
it reproducibly and record the outcome; do not mark an item verified without
attaching the observed result.

Everything that can be automated is covered by the test suite instead: paths
with spaces and non-ASCII components (`tests/Platform/PathSafetyTests.cpp`),
fixed-offset time-zone conversion across date boundaries
(`tests/Core/main.cpp`), read-only workspace opening and database backup /
recovery (`tests/Application`, `tests/Persistence`), and the whole headless
engine under ASan/UBSan in CI (`.github/workflows/sanitizers.yml`).

## 1. Removable storage

1. Place the workspace database on a USB drive (FAT32 or exFAT) mounted at a
   path containing a space (e.g. `E:/My Stick/equilorien/workspace.db`).
2. Open it read-write, create one responsibility, close the application.
3. Reconnect the drive and reopen: the responsibility is present.
4. While the application is open, pull the drive out. Expected: the next write
   reports an I/O error (never a silent success), and the workspace file on the
   drive is either the last committed state or a recoverable one.
5. Reinsert the drive and reopen. Expected: open succeeds from the last
   committed transaction; if not, the documented recovery flow restores it.

Record: filesystem, drive letter, observed error text, whether the database
reopened.

## 2. Multiple displays

1. Connect two displays with different scale factors.
2. Move the main window to each display, and across the seam.
3. Open a dialog while the window straddles the seam.

Expected: window and dialog remain fully visible, no clipped controls, no
layout jump on re-dock.

## 3. High-DPI

1. On Windows set the display scale to 100 %, 150 % and 200 % (one at a time),
   restart the application.
2. Check the week grid, the curve chart and the tables for clipped text or
   overlapping rows.

Expected: text stays legible and widgets stay aligned at every scale.
Automated rendering cannot prove this; screenshots are required.

## 4. Notifications and reminders

1. Disable the OS notification permission and schedule a reminder.
2. Expected: the reminder stays visible inside the application and no error is
   claimed to be delivered silently.
3. Re-enable the permission and confirm the reminder fires once (never twice).

Record: OS version, whether the notification was shown, and the in-app state.

## 5. Time zones and DST

1. Set the OS zone to one with a DST transition (e.g. `Europe/Berlin`) and
   create a recurring commitment spanning the transition.
2. Confirm the wall-clock time is preserved across the transition and that a
   nonexistent local time (spring-forward gap) is reported, not silently moved.

The fixed-offset converter used by the headless core is covered by tests; the
platform time-zone adapter is what needs a real OS zone database here.

## 6. Case-sensitive vs case-insensitive filesystems

1. On Linux (case-sensitive) and on Windows/macOS (case-insensitive), point the
   application at two paths that differ only in case.

Expected: on a case-sensitive filesystem they are two distinct locations; on a
case-insensitive one they resolve to the same database and the application
never corrupts it by writing through both names. `isWithin` already follows the
filesystem's convention per platform root and is unit-tested.
