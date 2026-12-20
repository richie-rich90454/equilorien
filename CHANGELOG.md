# Changelog

All notable changes to Equilorien are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/).

## [0.1.0] - 2026-12-20

The first release: a complete local-first desktop planning application with a
decision-optimization core.

### Added

- **Responsibilities** - universal responsibility entity, 13 lifecycle states,
  50 composable presets across academic, development, organizational and
  personal work, versioned profiles, typed dependencies with lags, partial
  progress and completion thresholds.
- **Academics** - seven grading kinds (total points, equal weights, weighted
  categories, individual weights, standards, custom formulas and their nested
  forms), dropped scores, exemptions, extra credit, replacement and retake caps,
  rounding policies, a safe formula evaluator, preparation-benefit curves,
  topic mastery shared across assessments, recovery policies and per-course
  goals. Non-interchangeable current, projected, expected, potential, maximum,
  target and required grade types.
- **Decisions** - an action-based decision engine, 36 registered metrics,
  finite-difference marginal benefit, explicit deadline consequences, slack,
  contingent recovery without double counting, counterfactual opportunity cost,
  protected/lexicographic/Pareto comparison, minimax regret, preference
  elicitation, value of information and evidence-only explanation traces.
- **Allocation** - marginal allocation with honest optimality reporting, exact
  multiple-choice-knapsack dynamic programming, grouped shared-preparation
  allocation, alternatives and minimum-sacrifice planning.
- **Scheduling** - interval algebra, bounded recurrence with DST-aware local
  times, deterministic constructive scheduling, min-cost matching,
  branch-and-bound, local search, an independent plan validator, freeze-horizon
  repair and explicit solver status.
- **Coordination** - participants without accounts, seven availability states,
  text/table/ICS/OCR ingestion, offline availability forms, meetings with
  quorum and fairness, tutor matching, club groups, rooms and cancellation
  reconciliation.
- **Scenarios** - isolated overlays, two-scenario comparison and threshold
  sensitivity, never mutating the real plan.
- **Insights** - conservative duration and preparation calibration, proposal
  lifecycle, model-quality metrics and workload analysis.
- **Desktop application** - nine workspaces, twelve calendar views, session
  management, persisted reminders, grade simulator, scenario management,
  decision analysis, coordination, backups, undo/redo, light and dark themes,
  German and Simplified Chinese translations and keyboard accessibility.
- **Persistence** - SQLite through the C API, a normalized strict schema,
  versioned transactional migrations, database classification, consistent
  backups and transfer copies.
- **Interoperability** - ICS import/export with UID reconciliation, CSV mapping
  with formula-injection protection, versioned `equilorien-*` JSON documents and
  local OCR through the engine shipped with Windows.
- **Platform** - portable mode that never redirects settings silently and never
  forces the database next to the executable.
- **Tooling** - headless CLI, 39 test suites, a 61-scenario reference corpus,
  tiered benchmarks and cross-platform CI.

### Known limitations

- macOS and Linux builds are verified by CI; only Windows binaries are
  distributed in this release.
- Image OCR uses the Windows OCR engine; other platforms can paste OCR text.
- Reminders are delivered only while the application is running.
- Complex workspace tables (decisions, scenarios, coordination) are backed by
  stored data but remain simpler than the specification's full ambition in a
  few places; unsupported controls are disabled with an explanation instead of
  pretending.
