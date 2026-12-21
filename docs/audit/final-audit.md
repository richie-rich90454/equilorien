# Equilorien final audit

**Date:** 2026-12-21
**Auditor:** independent final-audit agent
**Scope:** `PLAN.md` (all parts) against the working tree at `1ef9da2`.
**Method:** read-only inspection of source, headers, tests, build files and resources with grep/glob/read and reasoning. No build or test was executed (a parallel agent owns the build tree), so *verified* below means the behaviour was traced through the actual code path and a test exercising it exists; it does not mean the test suite was run during this audit.

The pre-existing `docs/audit/traceability-matrix.md` was treated only as a list of claims. Several of its **Verified** rows are contradicted by the current tree and are reported as findings below.

---

## 1. Per-area summary

Counts are of audited requirement groups (one or more PLAN sections), not of individual sentences. `Verified` = behaviour traced and integrated; `Partial` = the engine exists but at least one named requirement is absent or not connected to a user-facing path; `Missing` = no implementation.

| Area | PLAN refs | Verified | Partial | Missing |
|---|---|---|---|---|
| Responsibility framework, profiles, taxonomy, model families | §4, §6–§9 | 3 | 1 | 0 |
| Decision engine, metrics, alternatives, consequence, slack, opportunity cost, preferences | §10–§13, §38–§44 | 4 | 1 | 0 |
| Uncertainty, scenario-based objectives, sensitivity, confidence | §45–§48 | 2 | 1 | 0 |
| Academic workspace, grading policies, grade states, goals | §14–§17, §94 | 3 | 1 | 0 |
| Preparation models, marginal benefit, recovery, multi-assessment allocation, objectives, outputs | §18–§28 | 4 | 1 | 0 |
| Homework, question-level, essay, project, research, administrative, communication | §29–§35 | 3 | 1 | 0 |
| Scheduling, solver architecture, budgets, canonical plan, minimum sacrifice, validation, repair, revision | §50–§58, §65–§70 | 4 | 2 | 0 |
| Today, agenda, calendar, recurrence, reminders, sessions | §59–§64 | 4 | 1 | 0 |
| Scenarios and counterfactuals | §71–§75 | 2 | 2 | 0 |
| Coordination: participants, availability, ingestion, sharing, meetings, modes, fairness, tutoring, groups, rooms, cancellation | §76–§87 | 4 | 2 | 0 |
| Desktop UI, design language, accessibility, localization/RTL | §88–§98 | 3 | 4 | 0 |
| Ownership, portability, database operations, backup, ICS/CSV/interchange | §99–§109 | 4 | 2 | 0 |
| Privacy, logs, failure handling | §110–§115 | 2 | 0 | 0 |
| Layered architecture, concurrency, state/undo, persistence schema | §116–§132 | 3 | 1 | 0 |
| Explanations | §133–§136 | 1 | 2 | 0 |
| Mathematical correctness, verification, property tests, corpus, benchmarks, code quality | §137–§144 | 3 | 0 | 0 |
| Roadmap phases, release milestones, end-to-end scenarios, final standard | §145–§160, §178–§190 | 2 | 1 | 0 |
| Agent/process/governance requirements | §161–§177 | 0 | 0 | 0 |

Totals: **51 Verified, 23 Partial, 0 Missing**, plus **1 Externally blocked** and **2 Insufficiently verified** groups.

Additional measured facts from the tree: 90 schema tables (all referenced from source; the three `*_models` tables are accessed through a dynamically chosen table name), 50 registered responsibility presets, 15 model families, the 20 principal metrics plus advanced metrics, 83 corpus scenarios, 304 C++ source files and 172 test files.

---

## 2. Findings, most severe first

### F1. Expensive work still runs on the GUI thread; there is no cancellation or progress (MAJOR)

**Specification:** §125 (“Perform potentially expensive operations outside the main GUI thread … Use bounded background execution. Each job must have: input snapshot, cancellation mechanism, result type, error representation, progress state, source state revision.”), also §55 (cancellation, non-blocking interface, stale results).

**Source locations:**
- `src/Desktop/pages/AcademicsPage.cpp:718-721` (`runPreparation` calls the facade synchronously from a button slot) and `:803-815` (frontier re-solves the formulation repeatedly in the same slot).
- `src/Desktop/core/ApplicationWorkspaceFacade.cpp:3352-3468` (`runPreparation` builds and runs the planning pipeline inline), `:3471-3491` (`preparationFrontier` runs 10 solver runs inline).
- `src/Desktop/widgets/TimetableImportDialog.cpp:239-309` (OCR launches and waits for a local process in the dialog).
- `src/Application/JobRunner.{h,cpp}`: the only background executor. Grep over `src/Desktop` finds **no** reference to `JobRunner`, `QtConcurrent`, `QThread`, `QThreadPool`, `std::thread` or `std::async`.

**Observed behaviour:** every solver run, frontier sweep, OCR subprocess, import and backup verification executes on the main thread. The job runner is implemented and unit-tested but never used by the application. There is no progress display and no cancel action for a running optimization.

**Expected behaviour:** the named operations run off the GUI thread with an input snapshot, cancellation, progress, error and source revision, and an outdated result is never applied.

**Reproduction:** open a workspace, Academics → Preparation, click Run or the frontier action with a large available-time value; the window cannot repaint or cancel until the solver returns.

**Required corrective action:** route `runPreparation`, `preparationFrontier`, OCR, imports and backup verification through `JobRunner` (or equivalent), add cancel/progress UI, and refuse results whose source revision is stale.

**Evidence needed to close:** a desktop test proving the operation executes on a non-GUI thread and can be cancelled, plus a code path showing `JobRunner` used from a page.

---

### F2. Users cannot create custom responsibility types (MAJOR)

**Specification:** §8.5 (“Users must be able to create additional types without writing code … Custom types may inherit the configuration of a built-in preset and override … Custom profiles must be versioned. Changing a profile must not silently reinterpret historical data or remove previously populated fields.”)

**Source locations:**
- Engine support exists: `src/Responsibilities/Profile.{h,cpp}`, `src/Persistence` (`responsibility_profiles`, `responsibility_profile_versions`).
- Desktop: `src/Desktop/pages/ResponsibilitiesPage.cpp:518-734` only lists `m_facade->responsibilityProfiles()` in a combo box and renders `responsibilityProfileEditor(profileId)`.
- `src/Desktop/core/WorkspaceFacade.h:636-637` exposes only a list and a read-only editor view; there is no create/update/version operation. Grep over `src/Desktop` finds no “New type”, “Custom type” or profile-save action.

**Observed behaviour:** the user can choose one of the 50 built-in presets when creating a responsibility, but cannot define a new type, override its fields/defaults/reminder rules, or version it.

**Expected behaviour:** a user-facing authoring path for custom types with inheritance, overrides and append-only versioning.

**Reproduction:** Responsibilities → New responsibility → Type: the combo contains only built-in presets and there is no way to add one.

**Required corrective action:** add profile authoring (form plus application command) with validation and versioning, and expose it in the Responsibilities or Settings workspace.

**Evidence needed to close:** a desktop test that creates a custom profile from a preset, overrides a field, saves a new version and uses it on a responsibility without reinterpreting older data.

---

### F3. The six-dimension confidence report is never produced for a recommendation (MAJOR)

**Specification:** §48 (meaningful confidence dimensions: data completeness, estimation quality, model applicability, schedule feasibility, solution quality, recommendation stability; the example report).

**Source locations:**
- `src/Decisions/Confidence.{h,cpp}` implements `ConfidenceInputs`, `ConfidenceDimension`, `ConfidenceReport` and `buildConfidenceReport`.
- Grep over all of `src/` finds `buildConfidenceReport`/`ConfidenceReport` **only** in those two files (and `tests/Decisions/ConfidenceTests.cpp`). No engine run, facade or page calls it.
- `src/Desktop/pages/DecisionsPage.cpp` has no confidence section.

**Observed behaviour:** the report can be constructed but nothing assembles its inputs from a real decision or preparation run, and the user never sees any of the six dimensions.

**Expected behaviour:** each recommendation carries the structured report and displays it (at least in the Decisions and Academic preparation results).

**Reproduction:** run any decision or preparation analysis and inspect the result: no data-completeness, estimation-quality, model-applicability, feasibility, solution-quality or stability information is shown.

**Required corrective action:** populate `ConfidenceInputs` from the actual run (missing inputs, provenance, solver status, validation result, sensitivity) and render the report.

**Evidence needed to close:** a facade/engine test asserting the report is attached to a run, plus a desktop test that the dimensions are displayed.

---

### F4. CSV interoperability covers 4 of the 8 required record kinds (MAJOR)

**Specification:** §108 (“Support configurable import of: Assessments. Grade records. Responsibilities. Participants. Availability. Calendar entries. Resources. Historical work sessions.” and structured exports for the corresponding eight categories.)

**Source locations:**
- `src/Interoperability/Csv.h` (`enum class CsvRecordKind { Responsibility, Participant, Availability, GradeRecord };`).
- `src/Interoperability/Csv.cpp:872-918` (only those four kinds have field schemas).
- Desktop import exists only in the first-launch flow (`src/Desktop/main.cpp:143`, `src/Desktop/app/FirstLaunch.cpp:45,136`); `SettingsPage` has no import action, and `ApplicationWorkspaceFacade::importExternalData` accepts only `.ics`/`.csv`.

**Observed behaviour:** assessments, calendar entries, resources and historical work sessions cannot be imported from CSV; the same four kinds are the only export shapes. ICS covers calendar events and the JSON interchange covers a workspace package, but that does not satisfy the CSV requirement.

**Expected behaviour:** column-mappable import with preview, validation, duplicate handling and explicit missing-value behaviour for all eight kinds, and the structured exports.

**Reproduction:** choose Import external data with a CSV whose rows describe an assessment, a resource or a completed session: the kind is not recognised.

**Required corrective action:** add the missing record kinds to the CSV schema/import/export with tests and expose import from an open workspace.

**Evidence needed to close:** round-trip tests for each of the eight kinds.

---

### F5. Scenario comparison shows raw field diffs, not outcome dimensions (MINOR)

**Specification:** §74 (compare academic outcomes, expected completion, workload, time allocation, opportunity cost, disruption, remaining responsibilities, protected time, dependency consequences, recovery opportunities, robustness, resource usage, fairness; highlight distinguishing trade-offs).

**Source locations:** `src/Scenarios/Comparison.{h,cpp}` defines `ScenarioProfile`, `DimensionValue` and `DimensionComparison`, but grep finds no desktop caller. `src/Desktop/pages/ScenariosPage.cpp:371-449` compares only stored `ScenarioChangeView` old/new values.

**Observed behaviour:** the user sees which stored fields differ between two scenarios; no outcome, workload, fairness, robustness or resource comparison is presented.

**Expected behaviour:** the comparison engine’s dimensions are surfaced and only meaningfully differing metrics are shown.

**Reproduction:** create two scenarios changing different academic weights and compare them: the table lists field changes, not resulting academic outcome or workload.

**Required corrective action:** expose `scenarios::compare` through the facade and render its dimensions in `ScenariosPage`.

**Evidence needed to close:** a desktop test asserting the comparison table contains computed dimensions.

---

### F6. Fairness does not rotate inconvenient assignments (MINOR)

**Specification:** §83 (“Support different fairness objectives: … Rotate inconvenient time assignments.”)

**Source locations:** `src/Coordination/Fairness.h:14` (`enum class FairnessObjective { MinMax, MinSum, MinInequality };`), `Fairness.cpp`. Grep for “rotat” in `src/` finds only log rotation and a painter rotation.

**Observed behaviour:** min-max, min-sum and inequality objectives plus per-participant burden limits exist; rotation across repeated meetings does not.

**Expected behaviour:** a rotation policy that distributes inconvenient times over occurrences.

**Reproduction:** schedule the same recurring meeting several times with a fairness objective: the same participant can keep receiving the inconvenient slot.

**Required corrective action:** add a rotation objective/policy using historical burdens.

**Evidence needed to close:** a coordination test where burdens rotate across occurrences.

---

### F7. The Today “recommended next action” is still not a decision (MINOR)

**Specification:** §59 (answer what to do now/next, usable time, due soon, whether the plan is realistic, what is threatened by an overrun, worthwhile alternatives).

**Source locations:** `src/Desktop/pages/TodayPage.cpp:300-365`. The recommendation is the current or next scheduled entry, otherwise the nearest due responsibility.

**Observed behaviour:** now/next/usable time/due soon are shown and start/defer work, but there is no comparison of alternatives, no “what is threatened if this overruns” and no worthwhile alternative list.

**Expected behaviour:** the next action is chosen by comparing available alternatives and the page exposes threatened work and alternatives.

**Reproduction:** have two responsibilities due and one flexible session: Today recommends the scheduled/nearest item without comparing their value.

**Required corrective action:** use the DecisionEngine/AllocationEngine to rank candidates and add threatened-work and alternatives panels.

**Evidence needed to close:** a desktop test with competing responsibilities asserting the recommendation follows an explained comparison.

---

### F8. Localization is partial: app language does not set the locale, and sorting is not locale-aware (MINOR)

**Specification:** §98 (“Localized date and time presentation. Localized number formatting. Locale-appropriate sorting. … Right-to-left layout compatibility at the architectural level.”)

**Source locations:**
- `src/Desktop/app/LocalizationManager.cpp:58-107`: `apply` installs translators and calls `QGuiApplication::setLayoutDirection`, but never `QLocale::setDefault`.
- Widgets format with the ambient `QLocale()` (e.g. `src/Desktop/pages/CalendarPage.cpp:443`, `src/Desktop/widgets/CommonWidgets.cpp:52-68`).
- Grep over `src/Desktop` finds no `QCollator` or `setSortLocaleAware`; `ResponsibilitiesPage::applySort` uses plain proxy sorting and `QString` case-insensitive comparisons.

**Observed behaviour:** switching the application language to German or Chinese changes translated strings and (for an RTL language) layout direction, but dates/numbers keep the operating-system locale, and table sorting is code-point based rather than collation based.

**Expected behaviour:** display formatting and sorting follow the selected locale without changing stored semantics.

**Reproduction:** set the app language to German on an English-locale system: translated labels change but dates and decimal separators stay English; sort a table of accented titles.

**Required corrective action:** set `QLocale::setDefault` on language change and use `QCollator` for user-visible sorting.

**Evidence needed to close:** a desktop test for German date/number rendering and collated order.

---

### F9. Explanation levels and structured decision explanations are not exposed in the Decisions workspace (MINOR)

**Specification:** §133–§134 (Every recommendation connected to its evidence; concise, detailed and mathematical levels, with advanced users able to inspect the mathematical one).

**Source locations:** `src/Explanations/Trace.h:9-12` and `Renderer.cpp:46-105` implement all three levels. Grep finds no caller of `Renderer` outside `src/Explanations`. `src/Desktop/pages/DecisionsPage.cpp` has no explanation control (the page offers comparison, curve, alternatives, opportunity cost, sensitivity and missing inputs).

**Observed behaviour:** the engine can render three levels, but the Decisions workspace never displays an explanation or lets the user choose a level.

**Expected behaviour:** at least the concise explanation is shown with the recommendation and the mathematical level is inspectable.

**Reproduction:** select competing responsibilities in Decisions: there is no “why” or explanation-level control.

**Required corrective action:** build the explanation trace for the selected comparison and add a level selector.

**Evidence needed to close:** a desktop test asserting concise/detailed/mathematical text appears.

---

### F10. No automatic backup and no configurable backup retention (MINOR)

**Specification:** §106 (“Support: Manual backup. Optional automatic backup. Backup before migration. Configurable backup retention. …”)

**Source locations:** `src/Desktop/pages/SettingsPage.cpp:324-376` offers only “Back up now” and restore-to-location. Grep of `src/Persistence/Database.cpp` and the rest of `src/` finds no automatic-backup or retention setting. Pre-migration backup does exist (`Database.cpp:267-287`).

**Observed behaviour:** manual backup, verification, restore preview/target and migration backup work; nothing creates a backup automatically and nothing prunes old ones.

**Expected behaviour:** an optional automatic policy and a configurable retention count.

**Reproduction:** use the Backups tab: only manual actions are available.

**Required corrective action:** add an opt-in automatic backup policy and retention setting in the database/settings layer and expose it in Settings.

**Evidence needed to close:** a persistence test for retention pruning and an opt-in automatic trigger.

---

### F11. Plan revision applies whole revisions only (MINOR)

**Specification:** §70 (“Support: Apply all. Apply selected compatible changes. Reject. Preserve current plan. Compare alternatives. Lock particular entries. Recalculate. Applying a selected subset must also undergo feasibility validation.”)

**Source locations:** `src/Desktop/widgets/SessionPanel.cpp:375-392` previews a revision and then calls `applyPlanRevision()`; `src/Desktop/core/ApplicationWorkspaceFacade.cpp:2402-2470` keeps one pending revision and applies it wholly.

**Observed behaviour:** preview, reject and apply-all work; there is no per-change selection, no lock/recalculate inside the revision view, and no alternative comparison.

**Expected behaviour:** the user can apply a compatible subset, with validation of that subset.

**Reproduction:** request a revision with several moved entries: only a single Apply action is offered.

**Required corrective action:** expose the changes with checkboxes, revalidate the selected subset and add lock/recalculate.

**Evidence needed to close:** an application or desktop test applying a subset and rejecting an incompatible one.

---

### F12. Visualization coverage remains sparse (MINOR)

**Specification:** §95 (marginal-benefit curves, allocations, calendar timelines, workload distribution, grade sensitivity, topic mastery, dependency graphs, availability heatmaps, schedule-change comparisons, resource utilization, historical duration accuracy).

**Source locations:** custom widgets are `CurveChart`, `AvailabilityGrid`, `WeekGridWidget` (`src/Desktop/widgets/`), plus table views. Grep finds no dependency-graph, topic-mastery, grade-sensitivity chart or schedule-change-comparison widget.

**Observed behaviour:** curves, availability heatmap, week grid and workload tables exist; several listed visualizations do not.

**Expected behaviour:** each listed visualization that answers a meaningful question is available where relevant.

**Reproduction:** open the Projects, Academics or Scenarios workspace: no graph or change-comparison visualization.

**Required corrective action:** add the missing QPainter visualizations where they support a real decision.

**Evidence needed to close:** desktop tests for each added widget.

---

### F13. Decisions workspace omits recovery policies, constraint explanations and full recommendation dimensions (MINOR)

**Specification:** §93 (recovery policies, constraint explanations, full relevant metrics, sensitive assumptions, important missing inputs, opportunity cost).

**Source locations:** `src/Desktop/pages/DecisionsPage.cpp` builds comparison, benefit-model editor, alternatives, opportunity cost, sensitivity and missing inputs, but no recovery-policy or constraint panel; `ConfidenceReport` and `Renderer` are not used (see F3, F9).

**Observed behaviour:** several analytical sections are present, but a user cannot inspect recovery options, constraint results or solution quality in this workspace.

**Expected behaviour:** the workspace exposes each listed dimension or explains why it is not applicable.

**Reproduction:** select an assessment with a retake policy: no recovery information appears in Decisions.

**Required corrective action:** add recovery and constraint sections and reuse the explanation/confidence structures.

**Evidence needed to close:** a desktop test asserting those sections are populated.

---

### F14. Preparation allocation always uses a linear curve, and some objectives run on unpopulated inputs (MINOR)

**Specification:** §19.5 (user-defined curves and model selection), §28 (each objective must alter the formulation), §12.1 (unknown must remain distinguishable from zero).

**Source locations:**
- `src/Desktop/core/ApplicationWorkspaceFacade.cpp:3200-3220`: `item.curve.kind = academics::CurveKind::Linear;` unconditionally.
- Same builder never sets `baselineImprovement` or `recoveryProbability`; `importance` comes only from course goals (`AcademicConfiguration.cpp`).
- `src/Application/AcademicPlanner.cpp:146-175` falls back to documented conservative values when those are unknown.

**Observed behaviour:** stored benefit models (editable in Decisions) do not affect academic preparation curves; `MaximizeImprovementAboveBaseline`, `PrioritizeIrrecoverableOpportunities` and `MinimizeRecoveryDependence` operate on fallback values unless a goal or a known recovery policy happens to supply input.

**Expected behaviour:** the user’s curve/model choice and the assessment’s recovery information reach the planner, and each objective is driven by real inputs.

**Reproduction:** configure a non-linear benefit model for an assessment in Decisions, then run preparation: the allocation still uses the linear curve derived from preparedness/ceiling.

**Required corrective action:** read the stored curve/recovery probability/baseline into `PreparationAssessment`, or state in the UI that the linear model is the only supported one.

**Evidence needed to close:** a test where a stored curve changes the preparation allocation.

---

### F15. Applying a scenario is not undoable (MINOR)

**Specification:** §126 (user-data mutations pass through the application layer for undoable operations; undo/redo respects database consistency and state revisions), §71 (apply/discard).

**Source locations:** `src/Desktop/core/ApplicationWorkspaceFacade.cpp` `applyScenario` calls `m_workspace->applyScenario(id)` directly; `src/Application/Workspace.cpp` applies all changes in one transaction and rolls back on failure, but no undo command is recorded.

**Observed behaviour:** a failed apply leaves nothing written (good), but a successful apply cannot be undone through the undo stack; the scenario itself can be discarded/reset, not the applied changes.

**Expected behaviour:** consequential applies are undoable or the UI clearly states that they are not.

**Reproduction:** apply a scenario, then press Undo: the applied change remains.

**Required corrective action:** record the apply as a command with its inverse, or explicitly disclose non-undoability in the confirmation.

**Evidence needed to close:** a test applying and undoing a scenario.

---

## 3. Cannot be verified without hardware or an unavailable OS environment

Kept separate from implementation gaps; these are not evidence of failure.

- **Cross-platform operation (§141):** macOS and Linux builds, case-sensitive filesystems, removable storage, multiple users, other time zones, platform notification and tray availability, complete exit, portable database transfer. Only a Windows environment is available here; the CI matrix exists but was not observed running.
- **Performance targets (§142):** warm/cold launch, 50–110 MB memory, idle CPU, planning latencies and cancellation latency require a built, instrumented binary on specified hardware.
- **High-DPI, screen-reader and high-contrast behaviour (§97):** require a display and assistive technology. Accessible names, shortcuts and resizable panes are present in code.
- **Screenshot OCR on non-Windows systems (§79.1):** the bundled engine is Windows-only (`WindowsOcr.cpp`); on other platforms the configurable external OCR executable must be installed. The configuration UI and adapter are present and tested, but the engine itself is environment-dependent.
- **Portable distribution artifacts (§99, §141):** the Windows ZIP, macOS bundle and Linux archive/AppImage were not produced or exercised here.
- **DST and time-zone edge cases beyond the tested zone (§124):** one platform time-zone implementation was available; the corpus covers DST but not every zone rule.
- **Build and test execution:** not permitted in this audit (parallel build agents), so compile status and test pass rates are unverified.

---

## 4. Overall verdict

The mathematical and persistence core is substantially real: 50 presets composed from 15 model families, typed metrics with unknown kept distinct from zero, exact-rational grading, the four preparation-curve families, recovery modelled as a contingent action, an independent plan validator, a scenario overlay with typed values and template flows, coordination allocation for meetings/tutoring/groups/rooms, and 90 schema tables all reachable from repositories. The desktop has improved materially since the previous matrix: preparation now runs through the allocate → schedule → validate pipeline with an objective selector and a frontier, the responsibility editor is profile-driven, follow-ups are persisted and notified, shared topics/spacing/preferences are exposed, OCR is configurable, and RTL layout direction is set.

It is not yet complete against the specification. The most consequential remaining gaps are integration gaps rather than missing engines: expensive work still blocks the GUI with no cancellation (F1), users cannot author custom responsibility types (F2), the confidence report and explanation levels are never surfaced (F3, F9), and CSV interoperability covers half the required record kinds (F4). Scenario comparison, fairness rotation, Today’s recommendation, locale handling, automatic backups and subset revision application are narrower partials.

No critical defect (data loss, security breach, silent corruption) was found in this static audit. Because no build or test was run here, this verdict concerns code and integration as traced, not observed runtime behaviour.
