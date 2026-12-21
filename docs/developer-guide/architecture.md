# Architecture

This guide describes the architecture the code actually enforces. `PLAN.md` is
the product specification; where the two differ, the source tree is the fact and
`PLAN.md` is the intent.

## The one rule

The mathematical core never depends on Qt, and the Qt presentation layer never
contains business mathematics. No module below `Desktop` includes a Qt header,
and no CMake target below `Desktop` links `Qt6::Widgets`. The desktop reads and
writes only through the `WorkspaceFacade` interface.

## Layers and modules

Every module is one static library under `src/<Module>` with its own
`CMakeLists.txt`. There is a single include root, `src`, so headers are included
as `"Core/Types.h"`, `"Persistence/Database.h"` and so on.

| Layer | Modules | What they own |
|---|---|---|
| Core contracts | `Core` | Identifiers, semantic quantities, time, results and errors, logging. No domain policy. |
| Domain | `Responsibilities`, `Academics`, `Projects`, `Coordination` | Entities, profiles, grading, projects, participants, availability. |
| Decision and optimization | `Decisions`, `Allocation`, `Scheduling`, `Scenarios` | Metrics and benefit models, allocation solvers, scheduling and repair, scenario overlays. |
| Analysis | `Insights`, `Explanations` | Calibration proposals, workload analysis, structured explanation rendering. |
| Persistence | `Persistence` | SQLite C API wrappers, schema, migrations, repositories, backups. |
| Interoperability | `Interoperability`, `Platform` | ICS/CSV/JSON interchange, OCR ingestion, portable paths and OS services. |
| Application | `Application`, `Cli` | Use cases, workspace, undo, planning pipeline, background jobs, headless tooling. |
| Presentation | `Desktop` | Qt 6 Widgets pages, widgets and the facade adapter. |

## Dependency direction

Dependencies point downward. The links declared in the module `CMakeLists.txt`
files are the boundary:

- `Core` links nothing.
- `Responsibilities`, `Academics`, `Decisions`, `Allocation`, `Scheduling`,
  `Scenarios`, `Coordination`, `Insights`, `Explanations`, `Interoperability`
  and `Platform` link `equilorien_core`.
- `Projects` links `equilorien_responsibilities`.
- `Persistence` links `equilorien_core` and the vendored `sqlite3`
  (`third_party/sqlite`).
- `Application` links core, academics, allocation, explanations, persistence,
  responsibilities and scheduling.
- `Cli` links core, responsibilities, allocation, scheduling, interoperability
  and persistence.
- `Desktop` builds an object library `equilorien_ui` against `Qt6::Widgets`; when
  the full project is present it also links `equilorien_application` (and, for
  facade bridging, scenarios, coordination, insights and decisions).

Including a header from another module is possible because the include root is
shared, but the link graph is what a target is actually allowed to use. Keep new
dependencies consistent with the layer table rather than reaching upward.

## Where each engine lives

| Concern | Module and entry point |
|---|---|
| Semantic quantities, `Metric<T>`, `SolverStatus` | `src/Core/Types.h` |
| Responsibility presets, profiles, model families | `src/Responsibilities/Registry.h`, `Profile.h`, `ModelFamilies.h` |
| Grading policies, preparation, recovery, topics | `src/Academics/Grading.h`, `Preparation.h`, `Recovery.h`, `Topics.h` |
| Decision metrics, consequences, marginal benefit | `src/Decisions/DecisionEngine.h`, `Metrics.h`, `MarginalBenefit.h` |
| Allocation | `src/Allocation/Allocator.h` (`solveMarginal`, `solveDynamicProgram`, grouped variants) |
| Scheduling, validation, repair | `src/Scheduling/Scheduler.h`, `Validator.h`, `Repair.h`, `LocalSearch.h` |
| Scenario overlays and comparison | `src/Scenarios/Overlay.h`, `Comparison.h`, `Sensitivity.h` |
| Coordination, matching, fairness, rooms | `src/Coordination/Meeting.h`, `Matching.h`, `Fairness.h`, `Rooms.h` |
| Calibration and workload history | `src/Insights/DurationCalibration.h`, `WorkloadAnalysis.h` |
| Explanation rendering | `src/Explanations/Renderer.h`, `Trace.h` |
| Planning pipeline | `src/Application/PlanningPipeline.h` |

## How the desktop reaches the core

The chain is:

```
MainWindow (Qt)
  -> WorkspaceFacade (pure Qt interface, src/Desktop/core/WorkspaceFacade.h)
    -> ApplicationWorkspaceFacade (src/Desktop/core/ApplicationWorkspaceFacade.cpp)
      -> application::Workspace (src/Application/Workspace.h)
        -> persistence::Connection (src/Persistence/Connection.h)
          -> SQLite
```

- `src/Desktop/main.cpp` constructs `ApplicationWorkspaceFacade` when the build
  defines `EQUILORIEN_HAS_BACKEND`, otherwise `NullWorkspaceFacade`. The
  standalone desktop build therefore runs without a database.
- `ApplicationWorkspaceFacade::openOrCreate` inspects the file first, then calls
  `application::Workspace::open(path, false, true)` for an existing database
  (allowing migration) or `application::Workspace::createNew(path)`.
- `Workspace` holds one of the authoritative SQLite connection, one `UndoStack`
  and one monotonic `StateRevision` (`src/Application/StateRevision.h`). Every
  write passes through it, so a revision cannot advance behind the caller's
  back.
- The facade is read-only by contract: on a query failure it returns empty or
  invalid values and lets the page show an honest empty state; mutations return
  the actual error string.

Expensive work does not run on the GUI thread. `src/Application/JobRunner.h`
provides a bounded worker pool with cooperative cancellation and monotonic
progress. A job result carries the `StateRevision` it was computed from, and
`applyIfCurrent` refuses to apply a result from an outdated revision.

## Data and persistence boundaries

`Persistence` owns every connection. Records in `src/Persistence/Records.h`
deliberately do not reuse domain types; mapping happens at the edges. The
database location belongs to the user, and portable mode controls settings,
logs, cache and backups rather than where the database lives
(`src/Platform/PortableMode.h`).

## What is in flux

Modules are being changed concurrently. `ApplicationWorkspaceFacade` is the
largest bridge file and grows as pages are wired, so treat its exact method set
as moving; the stable contract is `WorkspaceFacade.h` plus the
`Workspace`/`Connection` chain above. Summary counts in `README.md` and the
implementation ledger lag the tree; do not copy them as facts.
