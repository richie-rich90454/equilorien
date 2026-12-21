# Database operations

Equilorien keeps authoritative data in one local SQLite file. The
`Persistence` module owns every connection; nothing else opens the file
directly.

## Identity and compatibility

- `PRAGMA application_id` is `0x45514C52` (`EQLR` in ASCII).
- `PRAGMA user_version` is the schema version. The current value is
  `kCurrentSchemaVersion` in `src/Persistence/Database.h`; the code is
  authoritative and this document deliberately does not repeat the number.
- A file is only adopted when its `application_id` matches. An unrelated
  SQLite database, a corrupted file, a locked file or a newer schema is
  reported by kind and never initialized or overwritten.
- On open: foreign keys are enabled, a busy timeout is set (default 5 s), WAL
  is requested for read-write connections, and `synchronous` defaults to
  `NORMAL`.
- Writes are short, serialized transactions. A connection belongs to one
  thread and is never shared.

## Inspection

`persistence::inspectDatabase(path)` opens the file read-only and returns the
`DatabaseKind` (`Missing`, `Unreadable`, `Corrupted`, `Locked`,
`UnrelatedSqlite`, `OlderEquilorien`, `CurrentEquilorien`, `NewerEquilorien`),
the application id, the user version, and a detail string.

From the CLI:

```text
equilorien-cli validate-database <file> [--json]
```

It also runs `PRAGMA integrity_check` for Equilorien databases.

## Creation and migration

- `createNewDatabase(path)` refuses to touch an existing file.
- `migrateToLatest(path, options)` refuses unrelated, newer, corrupted or
  missing files, takes a backup first, and applies the ordered migration
  steps inside transactions.

## Backup, transfer and restore

All three use the SQLite backup API, never a raw file copy.

| Operation | Function | Behavior |
| --- | --- | --- |
| Backup | `backupDatabase(source, destination)` | Consistent online copy. |
| Prepare transfer | `prepareForTransfer(source, destination)` | Checkpoints the source WAL (`TRUNCATE`), copies it, then verifies the copy's integrity. The source is otherwise unmodified. |
| Preview restore | `previewRestore(backup)` | Read-only description of what a restore would produce. |
| Restore | `restoreToNewLocation(backup, target)` | Refuses to overwrite an existing database. |

CLI:

```text
equilorien-cli prepare-transfer <database> <destination> [--json]
```

The destination should not exist. The command prints the copy's database
kind, application id, user version and integrity result, and exits non-zero
when the copy does not verify.

## Implementation

- `src/Persistence/Connection.{h,cpp}` - RAII connection, pragmas,
  checkpoint, integrity checks, backup.
- `src/Persistence/Database.{h,cpp}` - identification, creation, migration,
  transfer and restore.
- `src/Persistence/Repositories.{h,cpp}` - typed repositories.
- Tests: `tests/Persistence/`.
