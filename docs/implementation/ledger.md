# Implementation ledger

Living record of verified facts, remaining deficiencies and the next actionable
work. It never records intended work as completed.

## Verified facts

- The project builds on Windows (MinGW and MSVC through CI), Linux (GCC 13) and
  macOS (clang through CI).
- GitHub Actions `Build` passes on all three platforms; the `Quality` workflow
  (clang-format 22.1.8 + clang-tidy) passes.
- 65 CTest suites pass locally after full integration.
- The specification's allocation reference fixtures are reproduced exactly:
  150 minutes -> 4.85 (Chemistry 60, History 75, English 15, Calculus 0);
  195 minutes -> 5.56, next 15-minute block 0.18.
- The reference corpus contains 83 registered scenarios.
- German and Simplified Chinese catalogs are complete (851 of 851 messages at
  the time of writing); English is the source language.
- Release `v0.1.0` exists with the Windows portable archive; macOS and Linux
  are built and tested by CI, not distributed as binaries.

## Reproducible commands

```sh
cmake --preset mingw-debug
cmake --build --preset mingw-debug --parallel
ctest --preset mingw-debug
```

Portable package (Windows):

```powershell
powershell -ExecutionPolicy Bypass -File packaging/windows/package-portable.ps1
```

## Remaining deficiencies (from the specification audits)

These were open after the audit rounds and are being addressed by the current
integration and correctness workstreams:

- Engine panels that display stored data where interactive computation is
  required (decision marginal-benefit curve without a stored benefit model;
  meeting and tutoring panels not running their optimizers from the UI).
- Reminder categories that depend on a follow-up model that the schema does
  not yet represent.
- Scenario application limited to responsibility fields rather than every
  applicable entity category.
- Authoritative grading uses floating point; checked arithmetic and exact
  rational grading are missing.
- No sanitizer/memory-checking CI job.
- Runtime cross-platform checks (removable storage, high-DPI and mixed-DPI,
  screen-reader accessibility, multiple displays, notification behavior) are
  not automated; some need hardware.
- Right-to-left layout support is not implemented or exercised.
- Some schema tables are exercised only by migration, not by a repository.

## Known limitations that are not defects

- Reminders are delivered only while the application runs; there is no daemon.
- Image OCR uses the Windows OCR engine; elsewhere OCR text can be pasted.
- Absolutely optimal scheduling is not claimed; solver status is always
  explicit.

## Next actionable work

1. Finish the integration workstream (engines in the UI, follow-ups,
   scenario application, RTL, persistence coverage) and review its evidence.
2. Finish the correctness workstream (checked/rational arithmetic, sanitizer
   CI, adversarial tests) and review its evidence.
3. Run a fresh independent audit against PLAN.md that does not inherit these
   conclusions.
4. Integrate, run the full suite, push for CI, and only then update the
   completion status.
