# Equilorien

Understand the times. Choose what matters.

Equilorien is a portable native desktop application for personal planning,
decision optimization, scheduling and resource allocation. It is not a to-do
list with priority labels: it models what a responsibility is, what effort is
worth, what consequences follow from neglecting it, and when the resulting plan
can actually be scheduled.

## Stack

- C++20, Qt 6 Widgets, SQLite (C API)
- CMake + Ninja
- GPL-3.0-or-later

## Building

All dependencies are project-local; nothing is installed globally.

```sh
# Qt and MinGW are expected under .deps/Qt (see CMakePresets.json)
cmake --preset mingw-debug
cmake --build --preset mingw-debug
```

Build outputs are written to `build/`. The desktop executable is
`build/bin/equilorien.exe` on Windows.

## Tests

```sh
ctest --preset mingw-debug
```

The mathematical core is independently testable without a GUI. Test
executables live under `tests/`, one directory per module.

## Command-line tool

`equilorien-cli` runs the core without a GUI:

```
equilorien-cli validate-database <file>
equilorien-cli evaluate-scenario <file>
equilorien-cli validate-plan <file>
equilorien-cli benchmark <fixture>
equilorien-cli inspect-profile <file>
equilorien-cli list-presets
equilorien-cli create-database <file>
equilorien-cli import-ics <ics-file> <database>
equilorien-cli export-ics <database> <ics-file>
```

## Portable package

On Windows, after a Release build:

```powershell
powershell -ExecutionPolicy Bypass -File packaging/windows/package-portable.ps1
```

This assembles `dist/Equilorien` with the Qt runtime, a `portable.flag` marker and
`Data/` directories. The database location is chosen by the user, not forced
into the package.

## Repository layout

- `src/Core` - identifiers, time, units, error handling
- `src/Responsibilities` - universal responsibility model and profiles
- `src/Academics` - grading policies, assessments, preparation models
- `src/Projects` - projects, milestones, critical paths
- `src/Decisions` - metrics, benefits, consequences, uncertainty
- `src/Allocation` - marginal and dynamic-programming allocation
- `src/Scheduling` - constraints, recurrence, scheduling and validation
- `src/Scenarios` - isolated alternative planning
- `src/Coordination` - multi-person scheduling, groups, fairness
- `src/Insights` - calibration and historical analysis
- `src/Explanations` - structured decision explanations
- `src/Persistence` - SQLite storage, migrations, backups
- `src/Interoperability` - ICS, CSV and interchange formats
- `src/Platform` - portable mode, notifications, desktop integration
- `src/Application` - use cases, commands, undo/redo
- `src/Desktop` - Qt Widgets user interface
- `src/Cli` - headless command-line tool
- `tests/` - unit, mathematical, persistence and UI tests

## License

GPL-3.0-or-later. See `LICENSE`.
