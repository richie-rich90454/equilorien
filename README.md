# Equilorien

**Understand the times. Choose what matters.**

[![Build](https://github.com/richie-rich90454/equilorien/actions/workflows/build.yml/badge.svg)](https://github.com/richie-rich90454/equilorien/actions/workflows/build.yml)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-3255A4.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-3255A4.svg)](https://en.cppreference.com/w/cpp/20)
[![Qt 6 Widgets](https://img.shields.io/badge/Qt-6%20Widgets-41CD52.svg)](https://www.qt.io/)
[![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20macOS%20%7C%20Linux-3255A4.svg)](#building)
[![Local-first](https://img.shields.io/badge/local--first-no%20account%20%C2%B7%20no%20cloud%20%C2%B7%20no%20LLM-2E7D5B.svg)](#principles)

Equilorien is a portable desktop application for personal planning that does
more than store tasks. It models what each responsibility *is*, how much an
extra unit of effort is actually worth, what neglecting something costs, and
when the resulting plan can really fit into your calendar.

It runs fully offline: no account, no subscription, no telemetry, no cloud, and
no language model is required.

![Today workspace](docs/screenshots/01-today.png)

## Why not just a to-do list?

Conventional planners ask you to decide what matters, how long it deserves and
what to sacrifice when time runs out. Equilorien helps answer those questions:

- What is the most worthwhile thing to do now?
- How much more effort is worth investing in it?
- What do I lose by postponing this instead?
- Which opportunity is irrecoverable?
- What happens if my estimates are wrong?
- How should the plan change when reality changes?

Priorities are not a single score. Importance is a preference; a deadline is a
temporal condition; duration is a resource cost; recoverability changes the
consequences. Each enters the model in its proper role.

## What it does

- **Responsibilities, not just tasks** - 50 composable presets (academic,
  development, organizational, personal), typed dependencies, partial progress
  and thresholds, versioned profiles.
- **Academic intelligence** - major/minor weighting, total points, nested
  categories, dropped scores, retakes and caps, standards-based grading and
  custom formulas; preparation curves; shared topic mastery; grade sensitivity.
- **Decision analysis** - benefits, marginal benefit, consequences, slack,
  recovery without double counting, opportunity cost, Pareto alternatives,
  minimax regret, value of information.
- **Allocation** - exact dynamic programming when the problem is separable,
  marginal allocation when it is concave, and an honest status when it is
  neither.
- **Scheduling** - bounded recurrence, DST-aware local times, hard and soft
  constraints, an independent plan validator and minimally disruptive repair.
- **Coordination** - seven-state availability, meetings, fairness, tutor
  matching, club groups, rooms, and cancellation reconciliation without
  requiring participant accounts.
- **Scenarios** - isolated overlays that never touch the real plan.
- **Local-first data** - SQLite workspace at a location you choose, with
  portable settings, verified backups and explicit migrations.

## Screenshots

| Responsibilities | Academics |
|---|---|
| ![Responsibilities](docs/screenshots/03-responsibilities.png) | ![Academics](docs/screenshots/05-academics.png) |

| Decisions | Scenarios |
|---|---|
| ![Decisions](docs/screenshots/04-decisions.png) | ![Scenarios](docs/screenshots/06-scenarios.png) |

| Calendar | Coordination |
|---|---|
| ![Calendar](docs/screenshots/02-calendar.png) | ![Coordination](docs/screenshots/07-coordination.png) |

Screenshots are rendered from the real application against a demonstration
workspace.

## Building

Everything is project-local; no global installation is required.

Requirements: CMake 3.24+, Ninja, a C++20 compiler and Qt 6.8 (Widgets,
LinguistTools optional).

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

On Windows the repository's `CMakePresets.json` points at a project-local Qt and
MinGW under `.deps/`:

```sh
cmake --preset mingw-debug
cmake --build --preset mingw-debug
ctest --preset mingw-debug
```

The desktop executable is `build/bin/equilorien` and the headless tool is
`build/bin/equilorien-cli`.

### Portable package

```powershell
powershell -ExecutionPolicy Bypass -File packaging/windows/package-portable.ps1
```

This assembles `dist/Equilorien` with the Qt runtime and a `portable.flag`
marker. Settings, logs, cache and backups stay beside the application; the
database location is always yours to choose.

## Architecture

```
src/
  Core               semantic quantities, time, errors, identifiers
  Responsibilities   universal responsibility model, profiles, registry
  Academics          grading policies, assessments, preparation, recovery
  Projects           projects, milestones, critical paths
  Decisions          metrics, benefits, consequences, uncertainty
  Allocation         marginal and exact dynamic-programming allocation
  Scheduling         constraints, recurrence, scheduling, validation, repair
  Scenarios          isolated overlays, comparison, sensitivity
  Coordination       participants, meetings, fairness, groups, resources
  Insights           calibration and historical analysis
  Explanations       structured, evidence-only explanation rendering
  Persistence        SQLite (C API), schema, migrations, backups
  Interoperability   ICS, CSV, JSON interchange, OCR ingestion
  Platform           portable mode, paths, OS service interfaces
  Application        use cases, commands, undo/redo, workspace
  Desktop            Qt 6 Widgets user interface
  Cli                headless command-line tool
```

The mathematical core never depends on Qt and is tested headlessly. The desktop
layer never contains business mathematics. See
[docs/architecture/overview.md](docs/architecture/overview.md).

## Principles

- **Unknown is not zero.** Every value can carry its availability and
  provenance.
- **Honest solvers.** Proven optimum, bounded feasible, heuristic, proven
  infeasible and search cutoff are distinct results.
- **Independent validation.** A generated schedule is checked by a validator,
  not by the solver that produced it.
- **User sovereignty.** Nothing consequential is applied without confirmation.
- **Local-first.** Your data is a file you own and can move.

## Testing

The suite covers unit, mathematical, property-based, persistence,
interoperability, corpus and desktop tests across 25 CTest entries. CI builds
and tests on Windows, Linux and macOS.

## Contributing

Issues and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) and
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Security reports follow
[SECURITY.md](SECURITY.md).

## License

GPL-3.0-or-later. See [LICENSE](LICENSE) and
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
