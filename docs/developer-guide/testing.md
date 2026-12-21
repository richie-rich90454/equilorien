# Testing

The suite is split between a dependency-free harness for the mathematical core
and Qt Test for the desktop. Everything is registered with CTest, so one command
runs it all.

## Build and run

```sh
cmake --preset mingw-debug
cmake --build --preset mingw-debug --parallel
ctest --preset mingw-debug

# or with a plain build directory
ctest --test-dir build --output-on-failure
```

Useful filters:

```sh
ctest --test-dir build -N                      # list registered tests
ctest --test-dir build -R allocation           # one module
ctest --test-dir build -R "allocation|scheduling"
ctest --test-dir build --rerun-failed          # only what failed last time
```

Test executables are written to `<build>/bin` (`CMAKE_RUNTIME_OUTPUT_DIRECTORY`).

## The core harness

`tests/TestHarness.h` is a small header-only harness:

- `TEST(name)` registers a function at static-initialization time.
- `EXPECT_TRUE`, `EXPECT_FALSE`, `EXPECT_EQ` and `EXPECT_NEAR(actual, expected,
  tolerance)` record failures instead of aborting, so one test reports several
  problems.
- `runAll()` executes the registry, catches exceptions, prints `[ RUN ]` /
  `[ OK ]` / `[ FAIL ]` and returns non-zero on failure.
- Each module has a `main.cpp` (or `TestMain.cpp` / `test_main.cpp`) that calls
  `runAll()`.

It has no dependency on Qt, which is what keeps the core independently
testable.

## How a test target is registered

`tests/CMakeLists.txt` iterates every subdirectory of `tests/` that has a
`CMakeLists.txt` and adds it. The suite therefore grows as modules land. Each
module directory follows the same shape:

```cmake
# tests/Allocation/CMakeLists.txt
add_executable(equilorien_allocation_tests
    grouped.cpp main.cpp properties.cpp ExactnessTests.cpp)
target_link_libraries(equilorien_allocation_tests
    PRIVATE equilorien_allocation equilorien_test_support)
add_test(NAME allocation COMMAND equilorien_allocation_tests)
```

`equilorien_test_support` is an interface library defined at the top level. It
adds `tests/` to the include path and links `equilorien_core`, so a test can
include `"TestHarness.h"` and the module header it exercises.

To add a test target: create `tests/<Module>/CMakeLists.txt` with an
`add_executable`, link the module and `equilorien_test_support`, and call
`add_test`. No root file needs to change.

## Property tests

Property tests are ordinary harness tests that check invariants over generated
inputs with a fixed seed, so a failure is reproducible. They live next to the
unit tests:

- `tests/Allocation/properties.cpp` - allocation invariants.
- `tests/Academics/GradingPropertyTests.cpp` - grading policy properties.
- `tests/Interoperability/InterchangePropertyTests.cpp` - interchange round
  trips.
- `tests/Scheduling/PlanPropertyTests.cpp` - schedule invariants.
- `tests/Persistence/AtomicityPropertyTests.cpp` - transaction atomicity.

Prefer an invariant (monotonicity, determinism, "exact is never worse than
heuristic", round-trip equality) over a particular generated number.

## The corpus manifest

`tests/Corpus` is a manifest-driven scenario corpus. `CorpusManifest.h`
defines:

- `ScenarioRecord` with `name`, `family`, `assumptions`, `invariants`, an
  optional independently computed `reference`, and the body `run`.
- `ScenarioRegistrar`, which appends to the process-wide `manifest()` at static
  initialization.
- The `CORPUS_SCENARIO(name, family, assumptions, invariants, reference, body)`
  macro, which both registers the record and declares a normal harness `TEST`
  of the same name. A failure therefore names the scenario.

Scenario files are grouped by area (`AcademicScenarios.cpp`,
`SchedulingScenarios.cpp`, `CoordinationScenarios.cpp`,
`DecisionScenarios.cpp`, `ProjectScenarios.cpp`, `DataScenarios.cpp`).
`ManifestTests.cpp` checks the manifest itself. The number of registered
scenarios changes as the corpus grows; `docs/implementation/ledger.md` quotes a
count that may already be stale.

## CLI integration tests

`tests/Cli/CMakeLists.txt` drives the built `equilorien-cli` through CTest with
fixtures in `tests/Cli/fixtures`:

- Plain commands: `cli_help`, `cli_list_presets`, `cli_plan_valid`, ...
- Failure expectations: `set_tests_properties(... WILL_FAIL TRUE)` for an
  invalid plan, an unknown command or an unsupported schema.
- Structured output: the same commands with `--json`.
- Document interchange: `import-document` / `export-document` for profile,
  workspace, availability, plan and scenario.
- Stateful chains: tests share a database in the build directory and declare
  `DEPENDS` on the previous step (`create-database`, then import, then export).
- Content checks: `PASS_REGULAR_EXPRESSION` asserts the printed summary, for
  example `created=1` or `skipped=1` on a repeated ICS import.

Because these tests depend on the `equilorien-cli` target, they are added after
`src/Cli` in the top-level `CMakeLists.txt`.

## Desktop Qt tests

`tests/Desktop/CMakeLists.txt` runs only when `equilorien_ui` exists (full build)
or the desktop is configured standalone. It uses Qt Test:

- `desktop_smoke` - `tst_desktop_smoke.cpp`
- `desktop_features` - `tst_desktop_features.cpp`
- `desktop_academic_workflows` - `tst_academic_workflows.cpp`

Each links `equilorien_ui` and `Qt6::Test`, sets `AUTOMOC ON`, and runs with
`-platform offscreen`, so no display is needed:

```sh
ctest --test-dir build -R desktop --output-on-failure
```

`demo_recorder` is built from the same code but is not a functional test: it
renders the documentation demos. Only its script check
(`demo_recorder_script_check`) is registered as a test.

## Sanitizers

`.github/workflows/sanitizers.yml` covers the headless engine and application
workflows (the desktop needs Qt and is covered by the normal build matrix):

- **ASan + UBSan** on Ubuntu with both GCC and Clang:
  `-fsanitize=address,undefined -fno-sanitize=unreachable
  -fno-sanitize-recover=all -fno-omit-frame-pointer`, configured with
  `-DEQUILORIEN_BUILD_DESKTOP=OFF`, then `ctest`.
- **ASan** on Windows with MSVC (`/fsanitize=address /Zi`), since MSVC has no
  UBSan.

Locally, reproduce the Linux job with:

```sh
cmake -S . -B build-sanitized -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DEQUILORIEN_BUILD_DESKTOP=OFF \
  "-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-sanitize=unreachable -fno-sanitize-recover=all -fno-omit-frame-pointer" \
  "-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-sanitize=unreachable -fno-sanitize-recover=all -fno-omit-frame-pointer" \
  "-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined"
cmake --build build-sanitized --parallel
ctest --test-dir build-sanitized --output-on-failure
```

## Certification

The requirements ledger and its certifier are described in
`docs/requirements/README.md`. From the repository root:

```sh
python scripts/certify/certify.py
```

On the development machine the documented interpreter path is
`C:\Python314\python.exe`:

```powershell
C:\Python314\python.exe scripts\certify\certify.py
```

Options: `--json` for machine-readable output, `--repo-root <dir>` to certify
another checkout or fixture. Exit codes: `0` passed, `1` findings were printed,
`2` usage error. The certifier checks the recorded `PLAN.md` hash, requirement
references, dispositions and demonstration coverage; a `partial` or `missing`
disposition fails certification.

The certifier's own tests are:

```sh
python tools/certify/test_certify.py -v
```

Certification is not the test suite: passing CTest does not imply a passing
certifier, and vice versa.
