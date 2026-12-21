# Requirements ledger and certification

`docs/requirements/ledger.json` is the machine-readable record of every
requirement group in `PLAN.md`, and `scripts/certify/certify.py` is the command
that refuses to certify the product while any recorded gap remains.

The ledger is a traceability record, not a claim that the whole test suite was
executed. Dispositions that say `complete` mean the requirement has an
implementation reference plus automated or independent audit evidence.
Measured results (benchmarks, test runs) can be attached as `claims`, and a
claim without an evidence reference is a certification failure.

## Files

| Path | Purpose |
| --- | --- |
| `docs/requirements/ledger.json` | Requirement entries and the recorded `PLAN.md` hash |
| `scripts/certify/certify.py` | Certification command |
| `tools/certify/test_certify.py` | Self-tests for every failure mode |
| `tools/certify/fixtures/base/` | Fixture repository used by the self-tests |
| `docs/demos/coverage.json` | Demonstration coverage, produced by the demo workstream |

## Running certification

From the repository root:

```powershell
C:\Python314\python.exe scripts\certify\certify.py
```

Useful options:

```powershell
# machine-readable result
C:\Python314\python.exe scripts\certify\certify.py --json

# certify a different checkout or fixture
C:\Python314\python.exe scripts\certify\certify.py --repo-root <dir>

# run the certifier's own tests
C:\Python314\python.exe tools\certify\test_certify.py -v
```

Exit codes: `0` certification passed, `1` certification failed (findings were
printed), `2` usage error. Output is deterministic: findings are sorted by code,
subject and detail, and no network access is performed.

## Ledger format

Top level:

```json
{
  "schema_version": 1,
  "specification": { "path": "PLAN.md", "sha256": "<hash>", "lines": 6673 },
  "requirements": [ ... ]
}
```

Each requirement entry:

| Field | Meaning |
| --- | --- |
| `id` | Stable identifier, `PLAN-<section>` (or `PLAN-<first>-<last>` for a grouped range) |
| `title` | Short name of the requirement |
| `description` | What the requirement asks for, taken from the specification |
| `source` | `reference` (`PLAN.md §N`), `sections`, and a `quote` or `paraphrase` |
| `optionality` | `must`, `should` or `may` |
| `implementation` | Repository paths that implement it |
| `persistence` | Relevant database tables or storage notes |
| `ui_entry_points` | User-visible places where the capability is reachable |
| `demonstration_required` | Whether a demonstration feature must exist |
| `evidence.automated` | Test references: `{ "file": "...", "test": "optional test name" }` |
| `evidence.audit` | Independent audit references: `{ "document": "...", "reference": "§N" }` |
| `evidence.demonstration` | Feature ids from `docs/demos/coverage.json` |
| `disposition` | `complete`, `partial`, `missing`, `externally_blocked` or `not_applicable` |
| `limitations` | Remaining limitation; mandatory for anything not complete |
| `blocked` | For externally blocked work: `reason`, `environment`, `verification_protocol` |
| `claims` | Optional measured results: `{ "statement": "...", "evidence": { "file": "...", "reference": "..." } }` |
| `audit_summary` | The audit's justification, kept for review |

### Dispositions

- `complete` - implemented and backed by automated or audit evidence.
- `partial` / `missing` - a known gap. Certification fails.
- `externally_blocked` - cannot be checked here. Certification requires a
  defensible reason, the environment where it can be checked, and a non-empty
  executable verification protocol.
- `not_applicable` - only allowed for requirements whose specification wording
  is optional (`optionality: may`), and only with a recorded reason.

A requirement with a missing or unknown disposition is reported as
`UNCLASSIFIED`. Nothing is ever downgraded to obtain a pass: `partial` and
`missing` always fail, and `not_applicable` is rejected for mandatory
requirements.

## What the certifier checks

- `PLAN.md` is unchanged since its sha256 was recorded in the ledger
  (`SPEC_HASH_MISMATCH` otherwise).
- Every `source.sections` entry exists in `PLAN.md`; a supplied `quote` is
  actually present in those sections.
- Requirement ids are unique and every requirement is classified.
- Every implementation, test, audit and claim reference exists. A referenced
  test name must appear in the referenced test source (or under the referenced
  test directory). An audit reference must appear in the audit document.
- A `complete` requirement has at least one automated or audit evidence item.
- A claimed result has an evidence file and a reference inside it.
- Every user-facing capability (non-empty `ui_entry_points` or
  `demonstration_required`) has at least one verified demonstration feature.
- An externally blocked requirement has a reason, an environment and a
  protocol with executable steps.

## Demonstration coverage

`docs/demos/coverage.json` is owned by the demo workstream. Its schema:

```json
{
  "features": [
    {
      "id": "demo.feature-id",
      "specificationRef": "PLAN-50",
      "video": "docs/demos/video.mp4",
      "chapter": "Chapter name",
      "startSeconds": 12,
      "endSeconds": 48,
      "scenario": "What the user does",
      "expectedBehavior": "What should be observed",
      "evidence": ["docs/demos/notes.md"],
      "verified": true
    }
  ]
}
```

The certifier requires every field, a unique id, `verified: true`, an existing
video file, `startSeconds < endSeconds`, non-empty evidence paths that exist,
and a `specificationRef` that resolves to a ledger requirement id or section.
A missing coverage file is a failure, and each user-facing requirement without
a verified feature is reported individually.

## Updating the ledger

1. Implement or audit the requirement.
2. Update its `implementation`, `evidence` and `disposition`.
3. If `PLAN.md` changed, update the affected `source` entries first, then
   record the new hash:
   ```powershell
   C:\Python314\python.exe -c "import hashlib,pathlib;print(hashlib.sha256(pathlib.Path('PLAN.md').read_bytes()).hexdigest())"
   ```
   A hash mismatch is a deliberate stop: it means the specification moved
   without traceability updates.
4. Run the certifier and the self-tests.

Do not delete a failing requirement or mark it `not_applicable` to silence the
certifier. Fix the gap or record an honest limitation.
