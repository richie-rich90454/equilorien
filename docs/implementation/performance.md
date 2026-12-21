# Performance measurements (PLAN sections 142-143)

Measured 2026-12-21 on the reference development machine, in a **Release**
build, from `build/work-perf`. Every number below comes from a command that is
listed here; nothing is extrapolated or estimated.

## Environment

| Item | Value |
| --- | --- |
| Hardware | Intel Core Ultra 7 255H, 16 physical cores / 16 logical processors, 2.0 GHz base clock |
| Memory | 33,751,728,128 bytes (~31.4 GiB) |
| Operating system | Windows 11 Home (Chinese edition), version 10.0.26300, build 26300, x86_64 |
| Compiler | GCC 13.1.0 (MinGW-Builds, `x86_64-posix-seh-rev1`) |
| Qt build | Qt 6.8.3 `mingw_64` present in `.deps/Qt`; the CLI and benchmark executables do not link Qt |
| Build system | CMake 4.4.2, Ninja 1.13.2, CMake `Release` (`-O3 -DNDEBUG`), warnings `-Wall -Wextra -Wpedantic -Wshadow` |
| Desktop application | **not built** (`EQUILORIEN_BUILD_DESKTOP=OFF`), because `src/Desktop` and `src/Application` were being changed concurrently |

Configure and build (reproduction):

```powershell
cmake -S . -B build/work-perf -G Ninja -DCMAKE_BUILD_TYPE=Release `
  "-DCMAKE_CXX_COMPILER=$PWD/.deps/Qt/Tools/mingw1310_64/bin/g++.exe" `
  "-DCMAKE_C_COMPILER=$PWD/.deps/Qt/Tools/mingw1310_64/bin/gcc.exe" `
  "-DCMAKE_PREFIX_PATH=$PWD/.deps/Qt/6.8.3/mingw_64" `
  -DEQUILORIEN_BUILD_DESKTOP=OFF -DEQUILORIEN_BUILD_BENCHMARKS=ON
cmake --build build/work-perf --target equilorien-benchmarks equilorien-cli --parallel
```

`EQUILORIEN_BUILD_BENCHMARKS` is a new option in the root `CMakeLists.txt`,
default `OFF`; when it is `ON` the root adds `benchmarks/`.

## Planning-core benchmark (`benchmarks/benchmark.cpp`)

Command:

```powershell
$env:PATH = "$PWD\.deps\Qt\Tools\mingw1310_64\bin;$env:PATH"
.\build\work-perf\bin\equilorien-benchmarks.exe
```

The executable prints hardware, OS, compiler, build configuration, problem
size, dataset, solver limits and methodology with every block. Times are
best-of-N `steady_clock` wall clock; memory is the working-set delta around a
run (Windows process counters), which is a process-level approximation, not an
allocator-level count.

### Allocation (exact dynamic program vs. greedy marginal)

Budget in minutes, 15-minute increment, 8 benefit blocks per candidate.

| Tier | Candidates | Budget | Repetitions | DP ms | Marginal ms |
| --- | --- | --- | --- | --- | --- |
| personal-day | 20 | 480 | 20 | 0.029 | 0.098 |
| busy-student-week | 75 | 1,680 | 5 | 0.136 | 0.956 |
| academic-term | 200 | 21,600 | 1 | 1.760 | 42.020 |
| complex-month | 100 | 7,200 | 2 | 0.426 | 6.403 |

Both solvers reported `proven optimal` with equal objectives on every tier, so
the greedy marginal solver matched the exact optimum on these datasets (that
is an observation about these inputs, not a guarantee).

### Scheduling (greedy constructive scheduler + validator)

| Tier | Activities | Participants | Horizon | Fixed events | Build ms | Validate ms |
| --- | --- | --- | --- | --- | --- | --- |
| personal-day | 20 | 1 | 1 day | 1 | 0.021 | 0.025 |
| busy-student-week | 75 | 2 | 7 days | 14 | 0.146 | 0.319 |
| complex-month | 400 | 5 | 30 days | 150 | 1.883 | 11.272 |
| organization | 60 | 30 | 7 days | 210 | 0.445 | 0.435 |
| large-coordination | 40 | 100 | 14 days | 1,400 | 1.679 | 0.579 |

All tiers produced `feasible heuristic` plans with zero validator issues and
zero errors. Repetitions are 20, 5, 1, 1, 1 respectively: the last three rows
are single samples.

### Historical stress (statistics)

20,000 synthetic observations (mean, median, p90, MAD, IQR, weighted median,
Pearson correlation), 3 repetitions: **12.102 ms**.

## CLI benchmark fixtures

Command:

```powershell
$env:PATH = "$PWD\.deps\Qt\Tools\mingw1310_64\bin;$env:PATH"
foreach ($f in 'reference-150','reference-195','synthetic-small','synthetic-medium','synthetic-large') {
    .\build\work-perf\bin\equilorien-cli.exe benchmark $f
}
```

| Fixture | Repetitions | Greedy best ms | DP best ms | Objective |
| --- | --- | --- | --- | --- |
| reference-150 | 200 | 0.0039 | 0.0023 | 4.85 |
| reference-195 | 200 | 0.0041 | 0.0021 | 5.56 |
| synthetic-small | 50 | 0.0283 | 0.0090 | 16.2253 |
| synthetic-medium | 10 | 0.9904 | 0.1494 | 89.1258 |
| synthetic-large | 3 | 26.2881 | 2.1123 | 359.228 |

Both solvers reported `proven optimal` for every fixture.

## CLI startup and memory

Script: `benchmarks/measure-cli.ps1` (new, Windows-only).

```powershell
pwsh -NoProfile -File benchmarks/measure-cli.ps1 -Runs 20
```

Measured with `equilorien-cli.exe --help` (process start to exit, wall clock):

| Measurement | Value |
| --- | --- |
| Warm, minimum | 7.92 ms |
| Warm, median (n=20) | 9.03 ms |
| Warm, maximum | 85.02 ms (outlier; most runs 8-12 ms) |
| First run in a fresh shell (approximate cold) | 18.00 ms |

Working set while running `benchmark synthetic-large`, sampled every ~1 ms:

| Measurement | Value |
| --- | --- |
| Minimum sampled working set | 4.81 MB |
| Peak sampled working set | 4.87 MB |

The desktop application was not built, so none of these numbers describes the
Qt GUI process.

## PLAN 142 target comparison

Verdicts: **met**, **met (proxy)** (a measured component fits the budget but
the end-to-end user-facing operation was not measured), **not met**,
**not measurable here**.

| Metric | Target | Measured here | Verdict | Reason |
| --- | --- | --- | --- | --- |
| Warm application launch | < 1 s | CLI warm median 9.03 ms | met (proxy) | CLI measured; the Qt desktop application was not built or launched |
| Cold launch | < 2 s | first CLI run 18.00 ms | not measurable here | the OS file cache cannot be flushed without elevation, so the 18 ms run is not a true cold start; no desktop build |
| Typical application memory | ~50-110 MB | CLI peak ~4.87 MB | not measurable here | target is the Qt desktop application; the headless CLI proxy is far smaller and no GUI process was measured |
| Idle CPU | < 0.1% average | none | not measurable here | desktop application not built; the CLI has no idle state |
| Idle database writes | zero | none | not measurable here | needs a running application with database instrumentation |
| Basic next-action analysis | < 50 ms | none | not measurable here | no benchmark represents next-action analysis |
| Ordinary daily planning | < 100 ms | personal-day: 0.029 ms DP + 0.021 ms build + 0.025 ms validate = 0.075 ms | met (proxy) | component sum, not an end-to-end planning-pipeline measurement |
| Ordinary weekly planning | < 300 ms | busy-student-week: 0.136 + 0.146 + 0.319 = 0.601 ms | met (proxy) | component sum, not end-to-end |
| Small scenario comparison | < 500 ms | academic-term greedy 42.020 ms / DP 1.760 ms; complex-month greedy 6.403 ms / DP 0.426 ms | met (proxy) | allocation-only proxy; "scenario comparison" was not benchmarked as such |
| Interactive cancellation | < 100 ms where practical | none | not measurable here | no UI and no cancellation benchmark |
| Default background network | zero | none | not measurable here | no GUI run; no network instrumentation |
| GUI responsiveness | no prolonged blocking | none | not measurable here | no GUI built |

## PLAN 143 benchmarking tiers

| Tier | Benchmark representation | Result |
| --- | --- | --- |
| Personal day | allocation personal-day + 1-day scheduling | 0.029 / 0.098 ms; build 0.021 ms, validate 0.025 ms |
| Busy student week | allocation busy-student-week + 7-day scheduling | 0.136 / 0.956 ms; build 0.146 ms, validate 0.319 ms |
| Academic term | allocation academic-term (200 candidates) + 20,000-sample statistics | 1.760 / 42.020 ms; 12.102 ms |
| Complex personal month | allocation complex-month + 400-activity scheduling | 0.426 / 6.403 ms; build 1.883 ms, validate 11.272 ms |
| Organization | 60 activities, 30 participants, 7 days | build 0.445 ms, validate 0.435 ms |
| Large coordination | 40 activities, 100 participants, 14 days | build 1.679 ms, validate 0.579 ms |
| Historical stress test | 20,000 synthetic historical observations | 12.102 ms |

All datasets are generated in code (synthetic); no real user data is involved.
The scheduling benchmark uses the greedy constructive scheduler, so no
unbounded exhaustive optimization is attempted and no solver time limit is
needed. The benchmark's own solver limit for allocation is
`maxStates = 2,000,000`; no run hit it.

## Not measured, and why

- **Desktop GUI metrics** (application launch, memory, idle CPU, responsiveness,
  cancellation, background network, idle database writes): `src/Desktop` and
  `src/Application` were being modified concurrently and the desktop target was
  not built (`EQUILORIEN_BUILD_DESKTOP=OFF`). Measuring them needs a working GUI
  build, a display session and instrumentation.
- **True cold launch**: purging the Windows file cache requires administrator
  tools that were not available (and no global installs were made).
- **Basic next-action analysis**: no benchmark tier exercises it.

## Notes on interpretation

- Times are **best of N** as printed by the benchmark tools. For rows with
  N = 1 (academic-term allocation, complex-month/organization/large-coordination
  scheduling) this is a single sample, not a minimum.
- Startup numbers above are **median** (reported consistently, with min and max
  shown), because process launch is noisy; the single 85 ms outlier is included
  rather than hidden.
- Memory figures are working-set approximations. The benchmark's per-workload
  deltas were in the tens-to-hundreds of kilobytes (some `n/a` when the delta was
  zero or the counter did not grow); they are workload deltas, not application
  footprint.
- All release-build numbers here are already far below the PLAN targets for the
  measured planning components, but the PLAN targets that matter most for users
  (launch, memory, idle CPU, GUI responsiveness) are exactly the ones that
  require the desktop application and could not be verified in this
  environment.
