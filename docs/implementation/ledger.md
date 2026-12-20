# Implementation ledger

Living record of verified facts, remaining deficiencies and the next actionable
work. It never records intended work as completed.

## Verified facts

- Builds on Windows (MinGW and MSVC), Linux (GCC 13) and macOS (clang).
- GitHub Actions on the latest commit: `Build` passes on all three platforms,
  `Quality` (clang-format 22.1.8 + clang-tidy) passes, `Sanitizers`
  (ASan+UBSan with GCC and Clang, MSVC ASan on Windows) passes.
- 65 CTest suites pass locally after full integration.
- Reference allocation fixtures reproduced exactly: 150 minutes -> 4.85
  (Chemistry 60, History 75, English 15, Calculus 0); 195 minutes -> 5.56,
  next block 0.18.
- Reference corpus: 83 registered scenarios.
- German and Simplified Chinese catalogs complete (965 of 965 messages);
  English is the source language. Right-to-left layout is applied when the
  language requires it.
- Database schema v4 (follow-ups), with migrations 1-4 applied additively after
  a pre-migration backup.
- Release `v0.1.0` exists with the Windows portable archive; macOS and Linux
  are built and tested by CI.

## Reproducible commands

```sh
cmake --preset mingw-debug
cmake --build --preset mingw-debug --parallel
ctest --preset mingw-debug
```

Formatting (the exact version used by CI):

```powershell
.deps/qtvenv/Scripts/clang-format.exe --dry-run --Werror <files>
```

Portable package (Windows):

```powershell
powershell -ExecutionPolicy Bypass -File packaging/windows/package-portable.ps1
```

## Remaining deficiencies (from the latest implementation round)

- Tutoring allocation is not run from the coordination UI: there is no stored
  representation of tutor subjects/skills or student requests (the role/skill
  tables have no repositories or UI), so connecting it would require inventing
  profiles.
- Group and shared-resource allocation are not run from the UI; rooms and
  resources still lack repositories.
- Around 60 operational schema tables still have no typed repository or domain
  integration. Each needs a record type, repository, validation, transactional
  behavior and tests.
- Some reminder categories are not distinct yet (unresolved scheduling-conflict
  and configurable per-assessment preparation reminders need their feeds and
  preferences).
- Scenario application covers responsibilities, courses and assessments with
  text-valued fields; numeric and date fields need typed change values. There
  is no dependency graph between changed entities and no narrative explanation
  beyond the old-to-new change list.
- Hardware-dependent runtime behavior (removable storage, multiple and
  mixed-DPI displays, notifications, screen-reader semantics, real OS time
  zones) is documented with reproducible procedures in
  `docs/testing/hardware-validation.md` but is not verified.

These are not marked optional: they are the next work items.

## Known limitations that are not defects

- Reminders are delivered only while the application runs; there is no daemon.
- Image OCR uses the Windows OCR engine; elsewhere OCR text can be pasted.
- Schedules are never claimed to be optimal when they are heuristic; solver
  status is always explicit.

## Next actionable work

1. Add participant role/skill and student-request persistence, then wire the
   tutoring and group/resource allocators into the coordination UI.
2. Continue the persistence audit table by table, starting with the entities
   the UI already shows (assessments, grade records, topics, milestones,
   resources, decision runs, observations).
3. Add typed scenario change values and an entity dependency graph with
   narrative explanations.
4. Add the remaining reminder categories once their source feeds exist.
5. Run a fresh independent audit against PLAN.md that does not inherit these
   conclusions, and only then update the completion status.
