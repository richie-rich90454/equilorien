# Quality tooling and benchmarks

## Formatting and static analysis

- `.clang-format` - C++20, 4-space indent, 120 columns, Allman braces for
  function definitions and K&R braces for control statements, matching the
  style the code is written in.
- `.clang-tidy` - a focused check set: `bugprone-*`, `performance-*` (minus
  checks that only measure enum packing), `modernize-use-nullptr`,
  `modernize-use-override`, and a few `readability` checks that describe real
  waste. The noisiest style-only checks are disabled.
- `.github/workflows/quality.yml` - two jobs on `ubuntu-latest`:
  - `format`: pinned `clang-format` (22.1.8 via pip), runs
    `clang-format --dry-run --Werror` on C++ files changed by the event under
    `src/Core`, `src/Allocation`, `src/Scheduling`, `src/Application`,
    `src/Cli`.
  - `tidy`: installs `clang-tidy`, configures the project with
    `-DEQUILORIEN_BUILD_DESKTOP=OFF` (no Qt needed) to produce
    `compile_commands.json`, and runs `clang-tidy -p build` on changed `.cpp`
    files in the same directories.

Both jobs compare against the pull-request base (or the pushed commit's
parent) so that existing files are not reformatted wholesale.

Locally (Windows, LLVM on `PATH`):

```powershell
clang-format --dry-run --Werror src/Application/PlanningPipeline.cpp
clang-tidy -p build/work-c src/Application/PlanningPipeline.cpp
```

## Benchmarks

Target: `benchmarks/CMakeLists.txt`, source `benchmarks/benchmark.cpp`. The
root build does not add the directory by default, so it is opt-in:

```powershell
cmake -S . -B build/work-c ... -DCMAKE_PROJECT_INCLUDE=benchmarks/CMakeLists.txt
cmake --build build/work-c --target equilorien-benchmarks
build/work-c/equilorien-benchmarks.exe
```

(or add `add_subdirectory(benchmarks)` to the root `CMakeLists.txt`).

Tiers follow PLAN section 143:

| Tier | Workload |
| --- | --- |
| personal day | 20 responsibilities, allocation + one-day scheduling |
| busy student week | 75 candidates, 2 participants, seven-day scheduling |
| academic term | 200 assessment candidates over a 90-day budget |
| complex month | 100 candidates and 400 activities over 30 days |
| organization | 60 activities, 30 participants, 7 days |
| large coordination | 40 activities, 100 participants, 14 days |
| historical stress | 20,000 historical samples through the statistics functions |

Every block prints hardware (architecture, logical processors), OS, compiler,
build configuration, Qt (none - headless target), problem size, dataset,
solver limits and methodology before the numbers. Times are best-of-N
`steady_clock` wall-clock measurements. Memory is the working-set delta around
each run (Windows process counters or `/proc/self/status` on Linux); it is a
process-level approximation, not an allocator-level count, and is reported as
`n/a` where the platform offers no probe.

Measured on the reference development machine (Windows, 16 logical
processors, GCC 13.1, **Debug** build) for the initial implementation:

| Workload | Time |
| --- | --- |
| allocation, 20 candidates | DP 0.17 ms, greedy 0.62 ms |
| allocation, 75 candidates | DP 1.4 ms, greedy 6.8 ms |
| allocation, 200 candidates | DP 21 ms, greedy 544 ms |
| allocation, 100 candidates | DP 4.9 ms, greedy 64 ms |
| scheduling, 20 activities / 1 day | 0.17 ms build, 0.14 ms validate |
| scheduling, 75 activities / 7 days | 1.2 ms build, 2.0 ms validate |
| scheduling, 400 activities / 30 days | 30 ms build, 103 ms validate |
| scheduling, 60 activities / 30 participants | 1.0 ms build, 0.87 ms validate |
| scheduling, 40 activities / 100 participants | 4.0 ms build, 2.1 ms validate |
| historical statistics, 20,000 samples | 37 ms |

These are Debug-build measurements of the current code, not promises about a
release build or the desktop application. Re-run the benchmark on your own
machine instead of quoting these numbers.
