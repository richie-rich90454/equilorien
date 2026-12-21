# Implementation ledger

Living record of verified facts, remaining deficiencies and the next actionable
work. It never records intended work as completed.

## Verified facts

- Builds on Windows (MinGW and MSVC), Linux (GCC 13) and macOS (clang).
- GitHub Actions on commit 69283f8: `Build` succeeds on all three platforms,
  `Quality` (clang-format 22.1.8 + clang-tidy) succeeds, `Sanitizers`
  (ASan+UBSan with GCC and Clang, MSVC ASan on Windows) succeeds.
- 66 CTest suites pass locally after full integration.
- Reference allocation fixtures reproduced exactly: 150 minutes -> 4.85
  (Chemistry 60, History 75, English 15, Calculus 0); 195 minutes -> 5.56,
  next block 0.18.
- Reference corpus: 83 registered scenarios.
- German and Simplified Chinese catalogs complete; right-to-left layout is
  applied for languages that require it.
- Database schema v5. Every one of the 90 schema tables has a justified,
  tested access path; `schema_migrations` is deliberately owned by the
  migration engine alone.
- The desktop academic workbench runs the validated
  allocate -> schedule -> validate pipeline, supports all eleven objectives,
  an interactive marginal-benefit simulator, goals/topics/preferences,
  counterfactual queries, typed scenario changes with rollback and dependency
  explanations, a registry-driven responsibility editor, and configurable
  local OCR.
- The six-dimension confidence report exists in Decisions with no aggregate
  percentage.
- Release `v0.1.0` exists with the Windows portable archive.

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

## Remaining deficiencies

- Hardware-dependent runtime behavior (removable storage, multiple and
  mixed-DPI displays, notifications, screen-reader semantics, real OS time
  zones) is documented with reproducible procedures in
  `docs/testing/hardware-validation.md` but is not verified on this machine.
- The last independent traceability audit preceded the most recent
  implementation rounds; a fresh audit is required before any completion claim.
- A few coordination panels still expose stored data where a computation is
  only meaningful with inputs the workspace does not yet store; they are
  disabled with an explanation rather than faked.

## Next actionable work

1. Run a fresh independent audit against PLAN.md that does not inherit these
   conclusions.
2. Resolve every newly found gap.
3. Only then consider a completion statement.
