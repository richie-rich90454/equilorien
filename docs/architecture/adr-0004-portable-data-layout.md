# ADR 0004: Portable data layout

## Status
Accepted.

## Context
Equilorien is distributed as a portable desktop application, but user data
includes an SQLite database that may be large, shared between computers, or
placed on a different drive. Treating "portable" as "everything next to the
executable" would fight the user's ownership of their data and would break when
the application folder is read-only.

## Decision
- A `portable.flag` marker next to the executable enables portable mode.
- Portable mode manages only application-owned data: settings, logs, cache and
  backups, under `Data/`.
- The **database location is always user-selected** and remembered as a
  preference. It is never forced next to the executable.
- When the application folder is read-only, the application does not silently
  redirect. The user chooses a writable settings directory, accepts limited
  persistence, or opens the database read-only.
- Databases are identified by `application_id` and schema metadata. A file that
  merely ends in `.db` is never initialized or overwritten.
- Moving the database to another computer is supported through a consistent
  transfer copy (WAL checkpoint plus SQLite backup API), not by copying a live
  main database file.

## Consequences
Portable distribution and user-owned data coexist. Tests cover unrelated
database rejection, read-only directories, Unicode paths and cross-directory
moves.
