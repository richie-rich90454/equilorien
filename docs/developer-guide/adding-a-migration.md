# Adding a database migration

The persistence layer is in `src/Persistence`. Schema SQL lives in
`Schema.{h,cpp}`, the migration engine in `Database.{h,cpp}`, and repositories
in `Repositories.h` plus the `Repositories*.cpp` files.

## How the mechanism works

- **Identity.** `PRAGMA application_id` is `0x45514C52` (`EQLR` in ASCII,
  `kApplicationId` in `Database.h`). `PRAGMA user_version` is the schema
  version (`kCurrentSchemaVersion`).
- **Versioned SQL.** Each version has one function returning raw SQL:
  `schemaV1Sql()` through `schemaV6Sql()` in `Schema.cpp`. The current code is
  at version 6.
- **Ordered steps.** `schemaMigrations()` returns
  `MigrationStep{fromVersion, toVersion, description, sql}` in order (0->1,
  1->2, ... 5->6). A step's SQL may contain several statements and runs in one
  transaction.
- **Applying a step** (`applyMigrationSteps`): begin an `IMMEDIATE`
  transaction, execute the SQL, insert a row into `schema_migrations`, set
  `user_version`, commit. Any failure rolls the transaction back, so a step is
  all-or-nothing.
- **Creating a database** (`createNewDatabase`): refuses an existing file, sets
  the application id and `user_version = 0`, applies every step, and removes the
  half-created file if the schema does not reach the current version.
- **Migrating a database** (`migrateToLatest`): inspects the file first and
  refuses unrelated, newer, corrupted, locked or missing files; opens it
  read-write; takes a pre-migration backup; then applies the pending steps.
- **Pre-migration backup.** The copy is written next to the database (or into
  `MigrationOptions::backupDirectory`) as
  `<name>.pre-migration-v<version>-<epoch>.db` using the SQLite backup API, never
  a file copy. If the backup fails, migration does not start.
- **Inspection** (`inspectDatabase`) classifies the file as `Missing`,
  `Unreadable`, `Corrupted`, `Locked`, `UnrelatedSqlite`, `OlderEquilorien`,
  `CurrentEquilorien` or `NewerEquilorien`. A valid SQLite file without the
  Equilorien application id is reported, never adopted.

## Rules

1. **Additive only.** A migration may add tables, columns, indexes or triggers.
   Do not drop or rename existing objects or change constraints: an older
   database has to survive the upgrade with its data intact.
2. **Never edit a shipped migration.** Once a version is in `schemaMigrations()`,
   its SQL is frozen (the source comments say so explicitly, e.g. "Migration 5
   stays frozen"). Databases already at that version will never re-run it, so an
   edit only creates two divergent schemas that both claim the same version.
3. **One version per change set.** New SQL gets a new `schemaVN+1Sql()`, a new
   `MigrationStep`, and a bumped `kCurrentSchemaVersion`.
4. **No data invention.** Migrations may backfill from existing data, but a
   missing value must stay missing (NULL), not become zero.
5. **Keep `application_id` and `user_version` authoritative.** Do not repurpose
   either pragma.

## Adding one

1. Append a function in `src/Persistence/Schema.h`/`Schema.cpp`:

   ```cpp
   const char* schemaV7Sql(); // schema version 7: <what and why>, additive
   ```

   Write only additive SQL. `STRICT` tables, `TEXT` UUID primary keys and
   integer Unix-second timestamps follow the existing conventions.

2. Bump `kCurrentSchemaVersion` in `src/Persistence/Database.h` and add the step
   in `schemaMigrations()`:

   ```cpp
   MigrationStep{6, 7, "short description", schemaV7Sql()},
   ```

3. Add a case to `tests/Persistence/MigrationTests.cpp`: migrate an old database
   and assert the new objects exist, the version is current and a pre-migration
   backup was written. `TestSupport.h` provides temporary directories.

4. Run it:

   ```sh
   ctest --test-dir build -R persistence --output-on-failure
   ```

## Adding a repository for a new table

Repositories are thin typed wrappers over prepared statements.

1. Add a record struct to `src/Persistence/Records.h`. These structs
   deliberately do not reuse domain types; map at the edges.
2. Declare a repository class in `src/Persistence/Repositories.h`, holding a
   `Connection*` and following the documented conventions:
   - `insert` fills generated fields (id when empty, timestamps) and returns the
     stored record;
   - `get` returns `Result<optional<Record>>`, where `nullopt` means "no row";
   - `update` is optimistic and fails with `ErrorCode::Conflict` when the
     caller's `revision` is stale, then bumps the revision;
   - `remove` is a soft delete where the table has archival semantics;
   - `list` has a stable order (created_at, then id).
3. Implement it in the matching `Repositories*.cpp` (`Repositories.cpp`,
   `RepositoriesAcademics.cpp`, `RepositoriesProjects.cpp`, ...). Use
   `RepositorySupport.h` helpers (`generatedId`, `validateUuid`, `now`,
   `ensureTimestamp`, `Binder`, `optionalDouble`) and the RAII `Statement` and
   `Transaction` types. A NULL column stays `std::nullopt`; never coerce it to
   zero.
4. If you add a new `.cpp` file, list it in `src/Persistence/CMakeLists.txt`.
5. Add tests under `tests/Persistence/` (CRUD, optimistic conflict, NULL vs
   zero, and the ordering of `list`).
6. If the desktop needs the data, expose it through `application::Workspace`
   (`src/Application/Workspace.h`) and then through `WorkspaceFacade`; pages must
   not touch repositories directly.

## A note on stale numbers

`docs/database/operations.md` still says `user_version` is `2`. The code is the
authority and currently defines version 6. Update any document you rely on
rather than trusting a quoted number.
