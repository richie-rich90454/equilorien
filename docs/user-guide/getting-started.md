# Getting started

Equilorien is a portable desktop application for planning, deciding and coordinating your responsibilities. Everything you enter lives in a single local SQLite database file (`.db`). There is no account, no server and no subscription; the application works offline.

This guide describes the desktop application as it is built today. Where a control exists but cannot do anything yet, it says so instead of pretending otherwise.

## Installing and starting

- The application is a native desktop program for Windows, macOS and Linux.
- Your planning data is stored in a workspace database. Presentation preferences (theme, language, shortcuts, window behavior) are stored separately in an INI settings file managed by Qt.
- The binary can be started with `--database <path>` to open a specific workspace directly, bypassing the remembered location.

## First launch

The first time you start Equilorien, the **Welcome to Equilorien** dialog appears. It explains that everything is kept in a local database file and offers five ways to begin, plus **Not now**.

| Choice | What happens |
| --- | --- |
| **Create a new database** | A save-file dialog asks where the `.db` file should live. If a file already exists there, the app refuses with "A database already exists at that location. Open it instead." |
| **Open an existing database** | An open-file dialog asks for an existing `.db`. If none exists at the chosen path, the app says "No database exists at that location." |
| **Open a database read-only** | Same chooser, but the workspace is opened without write access. Useful for inspecting a copy or a file on a shared drive. |
| **Import external data (ICS/CSV)** | First choose an existing workspace database, then choose an `.ics` calendar file or `.csv` table. The data is imported into that workspace. Importing needs an existing database. |
| **Explore a demonstration workspace** | Choose where to create a new database; Equilorien fills it with demonstration data generated from the real domain APIs. Nothing is imported from the internet. |
| **Not now** | No workspace is opened. Every page shows an honest empty state until you open one. |

After a successful choice, the location is remembered. On later starts the remembered workspace opens automatically. If first launch already completed but no location is remembered, Equilorien asks you to open or create a workspace with a file dialog.

One caveat: if the remembered file was deleted or moved, Equilorien creates a new, empty workspace at that remembered path. Restore a backup (Settings > Backups) if you meant to recover the old data.

You can also open another workspace at any time:

- **Workspace > Open or create workspace...** (or `Ctrl+O`),
- **Settings > Workspace > Choose...**,
- the command palette (`Ctrl+K`) for navigation commands.

## Choosing a database location

- Any local path works, for example `Documents/Equilorien.db`.
- The workspace is one file. Copying that file copies your data.
- Prefer a location that is backed up and that you can write to. If you open a file on a read-only drive or folder, Equilorien either opens it read-only (when you chose that) or reports an error instead of silently discarding edits.
- Avoid opening the same database in two running copies of the application at once; SQLite allows it, but you can overwrite each other's changes.

## Read-only workspaces

Opening read-only is a deliberate mode. In it:

- Viewing, searching, comparing and exporting still work.
- Editing actions (creating responsibilities, sessions, scenarios, bookings and so on) are disabled, and pages explain that an open, writable workspace is required.
- The read-only choice is remembered with the workspace. Choose another workspace to edit again.

## Portable mode

Portable mode is for running from a USB stick or a folder that travels with you.

1. Place a file named `portable.flag` next to the application executable.
2. On start, Equilorien looks for a `Data` directory beside the executable and uses it for settings, logs, cache and backups, in this layout:
   - `Data/settings`
   - `Data/logs`
   - `Data/cache`
   - `Data/backups`
3. If `Data` is not writable, nothing is redirected silently. The app asks whether you want to choose a writable settings directory. If you decline, settings use the standard user configuration for that run only.

Portable mode affects where your *settings* live. The database location is still yours to choose, and the file can sit anywhere, including on the same stick.

## Backups and restore

Backups are managed in **Settings > Backups**.

- **Back up now** writes a consistent copy of the open workspace into a `backups` folder next to the database, named after the database plus a UTC timestamp. It requires an open, writable workspace.
- **Restore to new location...** copies a chosen backup to the file you choose. Open that file as a workspace afterwards; restoring does not switch the running application to it.
- **Verify a backup...** runs an integrity check on a backup file in the background, with a progress bar and a report when it finishes. It needs an open workspace.
- **Automatic backup**: enable "Back up automatically when the workspace opens", choose how many backups to keep (0 means keep all), and press **Save backup policy**. Pruning only removes files this workspace created in its own backup folder.
- The backup list shows each file's name, creation date and size.

Backups of the database do not include *external* attachment files stored outside the database directory. For a complete transfer, use `export-package` (see [cli.md](cli.md)), or run `attachments-check` first to see what would be left behind.

## Recommended first steps

1. Create a workspace (or open the demonstration workspace to look around).
2. Visit **Responsibilities** and use quick capture to add something real: `Chemistry test #academics due:2026-02-01 !high`.
3. Open **Today** to see what is scheduled and what Equilorien recommends next.
4. Add a course or assessment data under **Academics** if you want projections rather than just a task list.
5. Configure quiet hours and your theme under **Settings**.

Continue with [today-and-calendar.md](today-and-calendar.md).
