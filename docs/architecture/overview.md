# Architecture overview

Equilorien is a portable native desktop application. The mathematical core never
depends on Qt, and the Qt presentation layer never contains business
mathematics.

## Layers

| Layer | Modules | Rule |
|---|---|---|
| Core contracts | `Core` | Identifiers, semantic quantities, time, errors. No domain policy. |
| Domain | `Responsibilities`, `Academics`, `Projects`, `Coordination` | Own entities and domain validation. |
| Decision and optimization | `Decisions`, `Allocation`, `Scheduling`, `Scenarios` | Pure algorithms over domain inputs. |
| Analysis | `Insights`, `Explanations` | Derive observations and explanations, never authoritative facts. |
| Persistence | `Persistence` | SQLite C API, schema, migrations, backups. |
| Interoperability | `Interoperability`, `Platform` | Untrusted file formats, portable-mode paths, OS service interfaces. |
| Application | `Application`, `Cli` | Use cases, commands, undo, headless tooling. |
| Presentation | `Desktop` | Qt Widgets only; reads through `WorkspaceFacade`. |

## Decisions that the code enforces

1. **Semantic quantities are distinct types.** `Percentage` and
   `PercentagePoints` are not interchangeable, and a `Duration` is not an
   instant. Grading, weights and preparation curves use the type that matches
   their meaning.
2. **Unknown is not zero.** `Metric<T>` carries a value together with an
   `Availability` (`Known`, `Estimated`, `Defaulted`, `Derived`, `Unknown`,
   `NotApplicable`) and its provenance. A missing retake policy never becomes
   "retakes unavailable"; a missing weight never becomes 0%.
3. **Preferences are not predictions.** Ordinals, weights and user priorities
   never enter probability calculations. Intervals are not silently converted
   into distributions.
4. **Solvers report what they actually achieved.** `SolverStatus` distinguishes a
   proven optimum, a feasible result with a bound, a heuristic, a proven
   infeasibility, a search cutoff, cancellation and stale results. Failing to
   find a plan is never reported as proof that none exists.
5. **The solver is not its own authority.** Generated schedules pass an
   independent `validatePlan` before they are presented as executable.
6. **Scenarios are overlays.** Baseline state is never mutated; applying a
   scenario returns a validated change set for the caller to commit.
7. **The database location belongs to the user.** Portable mode controls
   settings, logs, cache and backups, not where the database lives. Unrelated
   SQLite files are reported, never adopted or initialized.
8. **The UI cannot fabricate data.** `WorkspaceFacade` returns empty or invalid
   values when something is unknown, and the pages show honest empty states.

## Allocation mathematics

`Allocation` provides two solvers:

- deterministic greedy allocation by successive marginal benefit, exact only
  for the separable discrete concave problem (and reported as heuristic when
  marginal benefits are not non-increasing);
- multiple-choice knapsack dynamic programming,

  `D_i(b) = max_{x in X_i, x <= b} [ D_{i-1}(b - x) + U_i(x) ]`,

  exact for the modeled separable discrete problem, including threshold and
  other non-concave benefit shapes.

The specification's reference example is a permanent test fixture: 150 minutes
across four assessments yields 4.85 combined grade points (Chemistry 60,
History 75, English 15, Calculus 0); 195 minutes yields 5.56 with the next
15-minute block worth 0.18.

## Persistence

SQLite is accessed through the C API with RAII wrappers (connection, statement,
transaction). The schema is versioned through `PRAGMA user_version`, identified
by `application_id`, migrated transactionally with a pre-migration backup, and
copied through the SQLite backup API rather than by copying files.

## Testing

Each module owns its tests under `tests/<Module>`. The mathematical core uses a
dependency-free harness (`tests/TestHarness.h`); the desktop uses Qt Test.
Implementation tests are complemented by independent reference fixtures,
property-based invariants (for example, the exact allocator never doing worse
than the heuristic) and CLI integration tests.
