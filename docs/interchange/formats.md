# Canonical interchange formats

Interchange documents are versioned JSON files. The implementation lives in
`src/Interoperability/Interchange.{h,cpp}`; JSON parsing and serialization are
in `src/Interoperability/Json.{h,cpp}`.

## Envelope

Every document is an object with:

| Field | Required | Meaning |
| --- | --- | --- |
| `format` | yes | Document family id (see below). |
| `schemaVersion` | yes | Integer version. The supported version is `1`. |
| `units` | yes | `"minutes"` or `"seconds"`; duration values use it. |
| `timeZone` | depends | Required for availability and plan documents; optional elsewhere. |

Families:

| Kind | Format id | Additional required fields |
| --- | --- | --- |
| workspace | `equilorien-workspace` | - |
| availability | `equilorien-availability` | `timeZone`, `from`, `to` |
| scenario | `equilorien-scenario` | `name` |
| profile | `equilorien-profile` | `displayName` |
| plan | `equilorien-plan` | `timeZone`; items need `id`, `title`, `duration` |

Instants are written as `YYYY-MM-DDTHH:MM:SSZ` (UTC). Dates are
`YYYY-MM-DD`; local times are `HH:MM` or `HH:MM:SS`.

## Compatibility rules

- Unknown optional fields are ignored on import.
- A known field with the wrong type is an error.
- An unknown `format` id is an error.
- An unsupported `schemaVersion` is an explicit error naming the version and
  the supported one. Documents are never silently upgraded.
- Imported files are untrusted: parsing enforces byte, depth, string and node
  limits.

## CLI

```text
equilorien-cli import-document <kind> <input> [--json]
equilorien-cli export-document <kind> <input> <output> [--json]
```

- `import-document` reads the document, validates it against its versioned
  schema and prints a summary. It never modifies a workspace.
- `export-document` validates the input and writes the canonical
  current-version form (normalized units, stable key order, pretty printed) to
  the output path.

`<kind>` is one of `workspace`, `availability`, `scenario`, `profile`, `plan`.

## Structured output and reproducibility

Every CLI command accepts `--json`. When the CLI runs an optimization
(`evaluate-scenario`), the JSON output contains a `reproducibility` object
with:

- `input_snapshot_hash` - FNV-1a hash of the canonical input document.
- `model_version` - allocation model version.
- `objective` - the objective id.
- `solver` - `dynamic-program` or `marginal-heuristic`, whichever produced
  the reported result.
- `limits` - budget, candidate count and per-candidate increments, plus the
  solver time limit when one exists.
- `seed` - `null`; the solvers are deterministic and take no seed.
- `status`, `objective_value`, `recommended_actions`.

Calendar (ICS) and CSV interchange are separate from these documents; see
`src/Interoperability/Ics.{h,cpp}` and `Csv.{h,cpp}` and the CLI
`import-ics` / `export-ics` commands.
