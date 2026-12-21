# Command-line tool

The desktop application ships with a separate command-line program, `equilorien-cli`, for validating files, inspecting databases, moving data and benchmarking the allocation solvers.

```
equilorien-cli <command> [arguments]
```

- Running with no arguments prints the usage text and exits with status **2**.
- `--help` or `-h` prints the usage text and exits with status **0**.
- An unknown command prints `error: unknown command '<name>'`, the usage text, and exits with status **2**.
- Every command accepts `--json` for machine-readable output.

## Exit codes

| Code | Meaning |
| --- | --- |
| 0 | Success |
| 1 | Invalid input, failed check, or an operation error |
| 2 | Usage error (wrong command, wrong number of arguments, unknown kind or fixture) |

Commands that always exit 0 unless they hit an error: `create-database`, `list-presets`, `benchmark`, `export-ics`, `export-csv`, `export-scenario`, `export-document`, `import-document` (validation mode).

Commands that return 1 on a failed check: `validate-database`, `validate-plan`, `inspect-profile`, `attachments-check`, `attachments-relocate`, `export-package`, `import-csv`, `prepare-transfer`.

## Input limits

Documents read by the CLI (JSON, ICS, CSV) are limited to 32 MiB. A larger file is rejected with a resource-exhausted error.

## validate-database `<file>`

Inspects a SQLite file and reports:

- `kind` - the database kind (current Equilorien, older Equilorien, newer Equilorien, foreign or not a database),
- `application_id` and `user_version`,
- whether it is an Equilorien database,
- an optional detail, and for Equilorien databases the SQLite `integrity` result.

Exit status:

- **0** for a current (or older) Equilorien database whose integrity check passes.
- **1** when the file is not an Equilorien database, the integrity check fails, or the file is a *newer* Equilorien database (even if it is otherwise intact).
- **2** for the wrong number of arguments.

```console
equilorien-cli validate-database Documents/Equilorien.db
kind=current_equilorien
application_id=...
user_version=...
equilorien=yes
integrity=ok
```

## evaluate-scenario `<file>`

Reads an `equilorien-scenario` JSON document and solves the allocation model in its `assumptions` object:

```json
{
  "assumptions": {
    "budgetMinutes": 150,
    "candidates": [
      { "id": "chemistry", "maxMinutes": 90, "blocks": [4.0, 3.0, 2.5] },
      { "id": "history", "maxMinutes": 120, "minimumMinutes": 15,
        "incrementMinutes": 15, "objectiveScale": 1.0, "blocks": [3.0, 3.0, 2.0] }
    ]
  }
}
```

- `budgetMinutes` and `candidates` are required.
- Each candidate needs `id`, `maxMinutes` and a `blocks` array of benefits per increment.
- `minimumMinutes`, `incrementMinutes` (default 15, must be positive) and `objectiveScale` (default 1) are optional.

The exact dynamic-programming solver runs first. If it reports no feasible solution within its state limit, the marginal heuristic is used instead and the output says so. The report contains the objective, solver status, per-candidate allocations and benefits, the marginal objective and status, and a reproducibility record (input snapshot hash, model version, solver, limits).

Exit **0** on success, **1** on a file, schema or allocation error, **2** for the wrong number of arguments.

## validate-plan `<file>`

Reads a plan document with `items` (`id`, `title`, `duration`, optional `startsAt`) and validates it with the scheduling validator. Items without a scheduled time are reported as unallocated. The output lists sessions, unallocated items and every issue with severity, code, entity and message.

Exit **0** when the plan has no errors (also for an empty plan), **1** when validation finds errors, **2** for the wrong number of arguments.

## benchmark `<fixture>`

Times the greedy and dynamic-programming solvers on a built-in fixture, repeating each run and reporting the best time in milliseconds. Fixtures:

- `reference-150`, `reference-195` - the four-course reference example at two budgets.
- `synthetic-small` - 10 candidates, 8 blocks each, 600-minute budget.
- `synthetic-medium` - 50 candidates, 12 blocks each, 3000-minute budget.
- `synthetic-large` - 200 candidates, 16 blocks each, 12000-minute budget.

Exit **0**, or **2** for an unknown fixture or wrong arguments.

## inspect-profile `<file>`

Reads a profile document and resolves `preferences.presetId` against the built-in responsibility registry. It prints the preset's category, version, fields (id, type, label, required, advanced, section) and model bindings.

Exit **0** when there is no preset or it resolves, **1** when the preset is unknown, **2** for the wrong number of arguments.

## list-presets

Takes no arguments. Lists every preset group and preset with field and model counts, then the total.

Exit **0**, or **2** if arguments are given.

## create-database `<file>`

Creates a new Equilorien workspace database at the given path. Exit **0** on success, **1** on failure, **2** for the wrong number of arguments.

## import-ics `<ics-file>` `<database>`

Imports an iCalendar file into an existing **current** Equilorien database (read-write).

- Events are reconciled by identity `(UID, RECURRENCE-ID)`, so importing the same file again updates instead of duplicating.
- Older rows imported before identity existed are adopted when their title and interval match, rather than duplicated.
- The summary reports `events`, `created`, `updated`, `adopted`, `skipped` and `unresolved`, plus parser diagnostics.
- All-day values are stored at UTC midnight. Floating times are treated as UTC. `TZID` values are reported rather than silently reinterpreted, because the CLI has no time-zone database.
- Events without a resolvable time are counted as unresolved and skipped.

Exit **0** after a completed import (even if some events were skipped or unresolved), **1** for a file, parse, database or transaction error, **2** for the wrong number of arguments.

## export-ics `<database>` `<ics-file>`

Exports every stored calendar event (from epoch through the year 2200) to an iCalendar file. Timed events are written in UTC; all-day events are written as dates. The UID is the event's external UID when present, otherwise its internal id.

Exit **0**, **1** on a database or write error, **2** for arguments.

## prepare-transfer `<database>` `<destination>`

Creates a consistent copy of the database at the destination (checkpointing the source write-ahead log). It reports the kind, application id, schema version and integrity result.

If the database has external attachments, it warns that the copy omits them and points to `export-package`.

Exit **0** when the copy's integrity check passes, **1** when it fails or an error occurs, **2** for arguments.

## attachments-check `<database>`

Lists every attachment with its status (`present`, `embedded` or `missing`), file name, stored reference and resolved path, and summarizes external, embedded and missing counts.

Exit **0** when nothing is missing, **1** when anything is missing or an error occurs, **2** for arguments.

## attachments-relocate `<database>` `<source-root>` `<destination-root>` `[--copy]`

Rewrites attachment references after their files are moved (default) or copied (`--copy`) from one root to another. It reports how many files were moved/copied, how many references were rewritten, and any missing files.

Exit **0** when no file is missing, **1** when some are (or on error), **2** for arguments.

## export-package `<database>` `<destination-directory>`

Copies the database and all external attachment files into a destination directory and writes a manifest. This is the complete transfer format; `prepare-transfer` copies only the database.

Exit **0** when nothing is missing, **1** when attachments are missing or an error occurs, **2** for arguments.

## import-csv `<kind>` `<csv-file>` `<database>` `[--map <column>=<field>]...` `[--duplicates skip|keep]` `[--dry-run]`

Imports tabular records into a current Equilorien database.

Kinds:

- `responsibility` (also `responsibilities`)
- `participant` (also `participants`)
- `availability`
- `grade-record` (also `grade-records`, `grades`)

A CSV header is usually enough; `--map` maps a source column to a target field, and can be repeated.

- Every row is validated first. If any row is invalid, the row issues are printed and **nothing** is imported (exit 1).
- Duplicates are skipped by default; `--duplicates keep` imports them anyway.
- `--dry-run` prints the row and duplicate counts without writing.

Exit **0** on success or dry run, **1** for invalid rows or a file/database error, **2** for usage errors.

## export-csv `<kind>` `<database>` `<csv-file>`

Writes records of the given kind (same kinds as `import-csv`) to a CSV file with canonical headers. Exit **0**, **1** on error, **2** for arguments.

## export-scenario `<database>` `<scenario-id>` `<output-json>`

Writes a scenario document from a stored scenario: its name, time zone UTC, and the assumptions/objectives stored as interchange payloads. Exit **0**, **1** when the scenario does not exist or on error, **2** for arguments.

## export-document `<kind>` `<input>` `<output>`

Document kinds: `workspace`, `availability`, `scenario`, `profile`, `plan`.

Validates a versioned JSON document and rewrites it in canonical, current-version, pretty-printed form. Unsupported schema versions and format mismatches are rejected, never silently upgraded.

Exit **0**, **1** for an invalid document or write error, **2** for arguments or an unknown kind.

## import-document `<kind>` `<input>` `[--database <db>] [--participant <id>] [--id <uuid>]`

Validates a document and, **without** `--database`, prints a summary (kind, schema version, units, time zone, name, item or window counts) and exits **0**. Nothing is modified.

With `--database`, it applies the document inside a transaction:

| Kind | Effect |
| --- | --- |
| `workspace` | Stores the document's name, time zone, units, modules and settings as workspace preferences. |
| `profile` | Stores display name, time zone, units and preferences as workspace preferences. |
| `availability` | Requires `--participant`, an existing participant and a UTC document; inserts its windows as availability. |
| `scenario` | Creates a scenario (using `--id` when given) with its assumptions and objectives as stored changes. |
| `plan` | Requires a UTC document; every item must have a scheduled time and reference an existing responsibility; creates a draft plan with its entries. |

Exit **0** on success, **1** on an error, **2** for usage errors.

## Note on "read-only" commands

The usage text says all commands are read-only except `create-database`, `import-ics` and `prepare-transfer`. In practice `import-csv`, `import-document --database` and `attachments-relocate` also write to the database or its attachment files, as described above. Treat those as modifying commands.
