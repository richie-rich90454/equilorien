# Post-integration audit

- **Date:** 2026-12-21
- **Auditor:** independent audit agent (spawned after the integration round)
- **Project root:** `C:\Users\rjian\Desktop\equilora`
- **Specification:** `PLAN.md` (4,760 lines, sections 1-190)
- **Method:** static, read-only inspection of the specification, the requirements ledger (`docs/requirements/ledger.json`, 154 entries), the certifier output (`scripts/certify/certify.py`, 43 findings) and the source tree. No builds or tests were run, per the audit brief and because parallel agents were working.
- **Independence:** no ledger disposition, agent summary or earlier audit was accepted as evidence. Every statement below was checked against the code or documentation named in it. Where an earlier record disagreed with the code, the code was taken as authoritative and the record was flagged.

This audit covers the 24 requirement groups named in the brief plus targeted spot checks (for example the claimed twelve calendar views). It does not claim to re-audit all 154 ledger entries.

---

## 1. Per-area summary

Result key: **verified** = the required behavior is present and integrated in the code; **partial** = something real exists but a required part is missing, not integrated, or not verifiable; **missing** = no implementation found.

| # | Area | Requirement(s) | Result | Short note |
|---|---|---|---|---|
| 1 | Progressive complexity | PLAN-4.1 | partial | Profile-driven editor and minimum-input defaults exist; advanced inputs are not all reachable (see PLAN-13). |
| 2 | Minimum/full-input operation | PLAN-13 | partial | Engine handles advanced inputs; UI configures only a subset of §13.4. |
| 3 | Intelligent responsibility editor | PLAN-91 | partial | Editor now rebuilds fields per profile; assessment preparedness/recovery and milestone parent/dependency fields are absent. |
| 4 | Academic workspace (model) | PLAN-14 | partial | Topics, goals, recovery models exist; the workspace still lacks preparation history and recovery-policy editing. |
| 5 | Academics workspace (UI) | PLAN-94 | partial | Goal editor, topic mastery and shared-topic views now present; allocation history and per-assessment recovery policies absent. |
| 6 | Academic goals / goal editor | PLAN-17 | partial | Goal editor now exists and feeds the planner; balance and credit-weighted modes are not offered in the UI. |
| 7 | Shared topic preparation | PLAN-21 | partial | Topics now flow into the planner and a shared-topic view exists; modeling is a mastery average, not the topic-entity graph of §21. |
| 8 | Preparation spacing in scheduling | PLAN-22 | partial | Spacing module, preference UI and a textual preview exist; the scheduler does not consume them. |
| 9 | Administrative consequences | PLAN-34 | partial | Admin preset exists; consequence model is generic (no documents/approval/opportunity-loss/reversibility fields). |
| 10 | Appointment entity | PLAN-6.2 | partial | Appointment exists only as a responsibility preset, not a distinct entity. |
| 11 | Availability package desktop path | PLAN-80 | partial | Engine + offline form exist; no desktop export/import path. |
| 12 | Visualizations | PLAN-95 | partial | Curves, heatmap, timelines, workload exist; dependency graph, grade-sensitivity chart, topic-mastery view and schedule-change comparison absent. |
| 13 | Accessibility and density | PLAN-97 | partial | Accessible names, shortcuts, density setting and themes exist; high-contrast and screen-reader verification absent. |
| 14 | Localization and locale formatting | PLAN-98 | partial | RTL layout direction, `QLocale` formatting and locale-aware sorting are implemented; runtime verification and compiled catalogs are not established. |
| 15 | OCR portability | PLAN-79.1 | partial | Built-in OCR is Windows-only; other platforms need an external engine. OS-dependent. |
| 16 | Performance targets | PLAN-142 | partial | Planning-core numbers measured; GUI launch/memory/CPU/responsiveness unmeasured. |
| 17 | Benchmarking tiers | PLAN-143 | verified | Organization and 100-participant tiers now exist in the harness and are reported. Numbers are single-machine, single-sample in places. |
| 18 | Phase 13 (refinement/release) | PLAN-159 | partial | Packaging, docs, localization and automation exist; cross-platform validation and GUI performance are not demonstrated. |
| 19 | Release milestones | PLAN-160 | partial | Foundation through Collaborative are implemented; "Mature public release" is not established. |
| 20 | Process/governance | PLAN-161-177 | partial | Prohibited technologies absent, ADRs/contracts exist; approval and reporting process cannot be verified from a repository. |
| 21 | Scenario analogues A-J | PLAN-178-187 | partial | A-I have corpus analogues; J is covered for directory/unicode moves but not cross-OS. |
| 22 | Overall product standard | PLAN-188-190 | partial | Most qualitative indicators are supported; cross-platform polish, GUI performance and full decision-engine integration are not established. |
| 23 | Allocation/scheduling separation | PLAN-50 | partial | Pipeline exists and is tested, but a desktop preparation path still calls the allocator directly. |
| 24 | Design philosophy | PLAN-88 | partial | Native Qt Widgets with themes and adjustable density; qualitative goals only partly judgeable from code. |

**Counts: verified 1, partial 23, missing 0.**

The low verified count is not a claim that 23 areas are broken. It means each of those areas still has at least one concrete, evidenced gap or unverifiable claim. Several are much closer to done than the ledger's limitation text suggests (see F1).

---

## 2. Findings, most severe first

### F1 [High] The certification state is stale relative to the code, in both directions

- **Specification:** PLAN-4.1, 13, 14, 17, 21, 91, 94, 97, 98, 142, 143.
- **Evidence:**
  - `docs/requirements/ledger.json` still says for PLAN-17: "the desktop only displays goals; there is no goal editor". The code has a full goal form, save/clear actions and a goal table at `src/Desktop/pages/AcademicsPage.cpp:374-414`, plus `saveCourseGoal`/`courseGoals` at `src/Desktop/core/ApplicationWorkspaceFacade.cpp:5016-5058` and goal application to the planner at `:4270`.
  - PLAN-14/94 say topic mastery and shared preparation are "not in the workspace". They are: `src/Desktop/pages/AcademicsPage.cpp:418-439` (topic and shared-topic tables) and `src/Desktop/core/ApplicationWorkspaceFacade.cpp:5134` (`groupSharedTopics`).
  - PLAN-21 says `PreparationAssessment` "carries no topic set". It now has `std::vector<std::pair<std::string, double>> topics` at `src/Application/AcademicPlanner.h:63`, is populated at `ApplicationWorkspaceFacade.cpp:4256-4258`, and `topicMasteryAverage` exists at `AcademicPlanner.cpp:75`.
  - PLAN-91/4.1 say the editor is "a fixed generic form" that "does not adapt its fields to the selected responsibility profile". `ResponsibilitiesPage.cpp:576-598` rebuilds the fields from `responsibilityProfileEditor(profile)` on every profile change.
  - PLAN-97 says adjustable information density is "not evidenced". `ThemeManager` exposes `Density`, and the Settings page offers Comfortable/Compact (`src/Desktop/app/ThemeManager.h:20-28`, `src/Desktop/pages/SettingsPage.cpp:115-119`).
  - PLAN-98 says RTL and localized date/number behavior are "not verified". `LocalizationManager` applies layout direction, sets a default `QLocale` and recognizes RTL languages (`src/Desktop/app/LocalizationManager.cpp:40-103`); pages format through `QLocale` and sort locale-aware (`ResponsibilitiesPage.cpp:219`).
  - PLAN-143 says organization and 100-participant tiers are "not clearly present". They are `benchmarks/benchmark.cpp:399-401` and are reported in `docs/implementation/performance.md:159-160`.
  - PLAN-142 says "no measurements were available". Measurements exist in `docs/implementation/performance.md`.
- **Observed:** the ledger's `limitations` and the certifier's findings describe an older tree. The certifier cannot see that the described gaps were closed, and it also cannot see whether the closing changes are correct.
- **Expected:** dispositions, limitations and evidence should track the code after every integration round; a CI run should regenerate them.
- **Severity:** High. Certification currently reports 43 failures, some of which are false negatives, while unverified recent code could equally hide real regressions. The record is unreliable in both directions.
- **Corrective action:** re-audit each stale entry, update `limitations`, add the new implementation/UI/evidence references, and re-run the certifier and test suite. Do not flip dispositions to `complete` on the strength of code presence alone.
- **Required evidence:** updated ledger entries with current file references, a passing certifier run, and test results for the newly referenced tests.

### F2 [High] A preparation allocation presented to the user is not checked for schedulability on the main desktop path

- **Specification:** PLAN-50 ("Allocation and scheduling must remain distinct"). The requirement itself wants separation, but an allocation shown as a plan must be validated, which is why PLAN §58 requires independent plan validation.
- **Evidence:** `src/Desktop/core/ApplicationWorkspaceFacade.cpp:4029` calls `application::planPreparation(request)` directly. The scheduling-aware pipeline exists and is called elsewhere (`:4456`, `:4626`, `:5306`) via `application::runPlanningPipeline`.
- **Observed:** the allocation produced at line 4029 is returned without a scheduling/validation step.
- **Expected:** user-facing preparation results go through the pipeline (allocate -> schedule -> validate) or are explicitly labeled allocation-only.
- **Severity:** High for product trust: a recommendation can be infeasible in the calendar while being shown as the plan.
- **Corrective action:** route this path through `runPlanningPipeline`, or label the result as an unchecked allocation in the UI.
- **Required evidence:** a test that the desktop preparation result carries a schedule feasibility status, and a UI assertion that the status is shown.

### F3 [High] Preparation spacing preferences are stored and previewed but never enforced by the scheduler

- **Specification:** PLAN-22 (distributed preparation, short vs long sessions, context switching, retention/spacing).
- **Evidence:** `SpacingPreference` is persisted (`ApplicationWorkspaceFacade.cpp:5146-5184`) and only turned into display strings by `preparationPlacement` (`:5186-5209`, shown at `AcademicsPage.cpp:1079`). `SchedulingInput` has no gap, session-count or spacing field (`src/Scheduling/Scheduler.h:28-44`). The pipeline forwards only `minimumSessionLength` (`src/Application/PlanningPipeline.cpp:109`).
- **Observed:** maximum sessions per day and minimum gap affect a preview label, not agenda generation.
- **Expected:** spacing constraints shape scheduled sessions, or the UI states that the preview is advisory only.
- **Severity:** High relative to the academic differentiator; the user can believe their preference is applied when it is not.
- **Corrective action:** add spacing constraints (max sessions/day, min gap, min/max session length) to the scheduling input and the pipeline, or label the preview as advisory.
- **Required evidence:** a scheduling test where a spacing preference changes the generated agenda, and a UI test that the saved preference reaches the pipeline.

### F4 [Medium] Appointment is not a distinct entity

- **Specification:** PLAN-6.2 entity table.
- **Evidence:** the only `Appointment` occurrence is the preset `personal.appointment` (`src/Responsibilities/Registry.cpp:502`). There is no Appointment type in `src/Scheduling/Entities.h`, `src/Projects/` or `src/Coordination/Meeting.h`.
- **Observed:** an appointment is represented as a fixed responsibility or a meeting.
- **Expected:** a distinguishable commitment entity, related to but not identical with a responsibility.
- **Severity:** Medium (data-model clarity; affects recurrence, participants and cancellation semantics).
- **Corrective action:** either add a first-class appointment entity, or record an explicit, justified mapping and close the requirement as a documented design decision.
- **Required evidence:** a schema/type reference and a persistence test, or an accepted ADR.

### F5 [Medium] Administrative obligations lack a consequence model

- **Specification:** PLAN-34 (deadline, documents, external processing time, approvals, penalties, opportunity loss, reversibility, alternative channels, dependencies).
- **Evidence:** the admin preset has only `authority`, `reference`, `fine-risk` (`Registry.cpp:493-497`). The ledger's own limitation says the model is generic.
- **Observed:** a five-minute registration with a permanent consequence cannot be distinguished from an ordinary five-minute task beyond generic fields.
- **Expected:** the fields §34 lists, at least as advanced profile fields.
- **Severity:** Medium (a core example in the specification's problem statement).
- **Corrective action:** add the missing fields to the administrative profile and bind them to the decision consequences.
- **Required evidence:** profile schema test plus a corpus scenario where a short admin task outranks long work because of opportunity loss.

### F6 [Medium] No desktop path for accountless availability sharing

- **Specification:** PLAN-80.1/80.2.
- **Evidence:** `AvailabilityPackage` is referenced only from `src/Coordination/` (no `src/Desktop` reference). The Coordination page offers text import only (`src/Desktop/pages/CoordinationPage.cpp:393-406`).
- **Observed:** a participant cannot export a request or import a response package from the application.
- **Expected:** generate/import the versioned package (and optionally the offline HTML form) from the Coordination workspace.
- **Severity:** Medium.
- **Corrective action:** add facade methods and Coordination page actions for package export/import.
- **Required evidence:** a desktop test that round-trips a package, and a demonstration feature.

### F7 [Medium] Advanced inputs are only partly configurable in the UI

- **Specification:** PLAN-13.4 (topic mastery, preparation curves, historical observations, score variability, custom grading formulas, target thresholds, shared effects, recovery probabilities, duration ranges, capacity constraints, alternative costs, future distributions).
- **Evidence:** topic mastery, grading policies, goals and spacing are editable (`AcademicsPage.cpp` tabs at `:93-101`). The preparation curve and several other inputs are constructed with fixed values in the facade (`ApplicationWorkspaceFacade.cpp:4018-4024`: linear curve, `minutesToMax = 120`).
- **Observed:** some advanced inputs are fixed in code rather than user-configurable.
- **Expected:** §13.4 inputs are configurable or explicitly documented as unavailable.
- **Severity:** Medium (limits the "advanced" progressive-complexity level).
- **Corrective action:** expose the remaining inputs or record them as deliberate unsupported features.
- **Required evidence:** UI tests for each exposed input; an updated honest-limitations list for the rest.

### F8 [Medium] Visualizations are incomplete against §95

- **Specification:** PLAN-95.
- **Evidence:** present: marginal-benefit curve (`CurveChart`), availability heatmap (`AvailabilityGrid`), calendar timelines (`WeekGridWidget`), workload table (`TodayPage.cpp:144`), topic tables (`AcademicsPage.cpp:433-438`), sensitivity tab (`:171`). Absent from `src/Desktop/widgets`: dependency graph, schedule-change comparison, resource-utilization view, historical duration accuracy view.
- **Observed:** roughly half of the listed visualizations exist.
- **Expected:** each listed visualization, or a documented reason to omit it.
- **Severity:** Medium.
- **Corrective action:** add the missing views or record an explicit scope decision.
- **Required evidence:** widget references and UI tests.

### F9 [Medium] OCR portability depends on the platform

- **Specification:** PLAN-79.1.
- **Evidence:** built-in OCR is `WindowsOcr` (PowerShell + Windows.Media.Ocr), listed unconditionally in `src/Desktop/CMakeLists.txt:77-78`. Other platforms require a local external OCR executable (`TimetableImportDialog.cpp:125`, `:339`).
- **Observed:** on macOS/Linux screenshot ingestion works only if the user installs and configures an OCR program.
- **Expected:** an honest platform statement and a documented fallback. The release notes do disclose this (`docs/releases/0.1.0.md:58`).
- **Severity:** Medium, but this is partly OS-dependent (see section 3).
- **Corrective Action:** document the requirement in the UI (already partly done via the disabled checkbox and tooltip) and test the external-engine path on another platform.
- **Required evidence:** a non-Windows OCR test run or a recorded externally-blocked entry with a protocol.

### F10 [Medium] Performance targets are only partly measurable here

- **Specification:** PLAN-142.
- **Evidence:** `docs/implementation/performance.md` reports planning-core numbers and explicitly marks GUI launch, memory, idle CPU, responsiveness and cancellation as "not measurable here" because the desktop target was not built. PLAN-141 (cross-platform testing) is itself `externally_blocked` in the ledger.
- **Observed:** the algorithmic targets are comfortably met on the measured components; the user-facing targets are unmeasured.
- **Expected:** measured desktop launch, memory, idle CPU and responsiveness on at least one platform.
- **Severity:** Medium. This is an environment/verification gap more than an implementation gap.
- **Corrective action:** build and instrument the desktop application on a machine with a display session.
- **Required evidence:** a performance report containing GUI process numbers.

### F11 [Medium] The "Mature public release" milestone is not established

- **Specification:** PLAN-160, PLAN-159.
- **Evidence:** only `docs/releases/0.1.0.md` exists. It describes 0.1.0 and lists known limitations (Windows-only distributed binary, OCR, reminders, simplified panels). Cross-platform validation and GUI performance remain open (F9, F10).
- **Observed:** Foundation through Collaborative functionality is implemented and tested in the repository; the mature-release criteria (polished, benchmarked, documented, cross-platform) are not all met.
- **Expected:** the milestone table's final row genuinely working before it is announced. §160 explicitly forbids announcing a milestone because source files exist.
- **Severity:** Medium.
- **Corrective action:** keep 0.1.0 labeled as an early release and do not claim the mature milestone.
- **Required evidence:** cross-platform runs, GUI benchmarks and a release checklist.

### F12 [Medium] Scenario J is not covered across operating systems

- **Specification:** PLAN-187.
- **Evidence:** `tests/Corpus/DataScenarios.cpp` has `data_database_moved_directory` (`:265`) and `data_unicode_path` (`:109`). There is no test that moves a workspace from one OS to another.
- **Observed:** moving a database between directories and unicode paths works; moving from Windows to macOS/Linux is untested.
- **Expected:** a documented, tested transfer procedure across platforms, or an explicit externally-blocked entry.
- **Severity:** Medium.
- **Corrective action:** add a cross-platform transfer test in CI or classify it as externally blocked with a protocol.
- **Required evidence:** a CI matrix run or a recorded blocked entry.

### F13 [Medium] Shared-topic preparation is approximated, not the entity graph of §21

- **Specification:** PLAN-21.
- **Evidence:** `PreparationAssessment.topics` is a flat list of (topic, mastery) pairs (`AcademicPlanner.h:63`) and the planner scores the average mastery (`AcademicPlanner.cpp:75`). Topics are stored as observations (`ApplicationWorkspaceFacade.cpp:4183-4258`, `:5503-5518`). `GroupedAllocator` exists but is not referenced from `src/Application` or `src/Desktop`.
- **Observed:** overlapping preparation is recognized at the assessment level; the group-aware allocator is exercised only by the corpus.
- **Expected:** shared mastery state updated by preparation and evaluated by each assessment, with prerequisites and historical observations as topic entities.
- **Severity:** Medium (the requirement's central double-counting concern is partly handled, not fully).
- **Corrective action:** carry topic identifiers (not just averaged mastery) into the planner and use the grouped allocator in the desktop path.
- **Required evidence:** a desktop-level test that two assessments sharing one topic are not double-charged.

### F14 [Low] Accessibility verification is incomplete

- **Specification:** PLAN-97.
- **Evidence:** 85 occurrences of accessible-name/description APIs and keyboard shortcuts exist across `src/Desktop`. There is no high-contrast mode and no screen-reader test. Density is now adjustable (`ThemeManager.h:20-28`) and shortcuts are remappable in the Settings page (`SettingsPage.cpp:226-267`, wired to `MainWindow::installShortcuts`).
- **Observed:** labels, keyboard paths, density and configurable shortcuts exist; verification of contrast and screen readers does not.
- **Expected:** high-contrast usability and screen-reader compatibility where supported.
- **Severity:** Low-Medium (implementation partly present; evidence absent).
- **Corrective action:** add a high-contrast theme and an automated accessibility check; record a manual screen-reader pass.
- **Required evidence:** an accessibility test report.

### F15 [Low] Localization is implemented but not runtime-verified, and compiled catalogs are not established

- **Specification:** PLAN-98.
- **Evidence:** `LocalizationManager` applies `QGuiApplication::setLayoutDirection`, sets `QLocale`, loads `.qm` from disk or resources (`LocalizationManager.cpp:78-103`). The repository contains `.ts` catalogs only (`resources/translations/equilorien_de.ts`, `equilorien_zh_CN.ts`); no `.qm` files were found. `QLocale` formatting and `setSortLocaleAware(true)` are used across pages.
- **Observed:** the architecture supports all §98 items; no test demonstrates a translated UI, RTL mirroring or locale-specific dates at runtime.
- **Expected:** verified localized behavior.
- **Severity:** Low.
- **Corrective action:** compile catalogs during the build and add a UI smoke test per language.
- **Required evidence:** a test or screenshot for each locale.

### F16 [Low] Process and governance requirements are not verifiable from the repository

- **Specification:** PLAN-161-177.
- **Evidence:** `.github/`, `docs/architecture/` (5 ADRs) and `docs/implementation/` exist. Nothing in a repository can prove that integration approvals were obtained or that agents reported as §176 requires.
- **Observed:** artifacts exist; process compliance is unverifiable.
- **Expected:** an honest statement rather than a `complete` disposition.
- **Severity:** Low (governance, not product behavior).
- **Corrective action:** keep the disposition honest; optionally record process evidence (PR approvals, agent reports) outside the code tree.
- **Required evidence:** links to approvals/reports if they exist.

### F17 [Low] Goal editor is real but does not offer every goal mode the engine supports

- **Specification:** PLAN-17.
- **Evidence:** the UI offers Target, Minimum and Lexicographic (`AcademicsPage.cpp:396-399`). `src/Academics/Goals.h` implements threshold, credit-weighted, lexicographic and balance. `applyCourseGoals` reaches the planner (`ApplicationWorkspaceFacade.cpp:4270`).
- **Observed:** balance and credit-weighted goals cannot be created in the UI.
- **Expected:** every required goal type is reachable, or the omission is documented.
- **Severity:** Low.
- **Corrective action:** add the remaining modes to the goal form.
- **Required evidence:** UI test for each mode.

### F18 [Low] Academic workspace still lacks preparation history and recovery-policy editing

- **Specification:** PLAN-14, PLAN-94.
- **Evidence:** `AcademicsPage` has Courses, Grading, Assessments, Sensitivity, Simulator, Preparation, Goals & topics, Preferences and Counterfactuals tabs (`:93-101`). Recovery opportunities appear only as output of a preparation run (`:867`). No preparation-history view or per-assessment recovery policy editor was found.
- **Observed:** most of the workspace is present; these items are not.
- **Expected:** the full academic workspace of §14/§94.
- **Severity:** Low.
- **Corrective action:** add a preparation-history table and recovery-policy editing.
- **Required evidence:** UI tests.

### F19 [Info] Release notes claim cross-platform validation that the ledger says is externally blocked

- **Specification:** PLAN-141, PLAN-159, PLAN-188.
- **Evidence:** `docs/releases/0.1.0.md:34-38` says macOS and Linux are "Built and tested by CI". The ledger marks PLAN-141 `externally_blocked`. `.github/` exists but no CI result is available in this checkout.
- **Observed:** two records disagree about the same fact.
- **Expected:** one honest statement.
- **Severity:** Info/Low, but it matters for the overall verdict.
- **Corrective action:** reconcile the release note with the ledger, citing the actual CI run or removing the claim.
- **Required evidence:** a CI run URL or a corrected release note.

---

## 3. Hardware- or OS-dependent verification (separate from implementation gaps)

These are not code defects and cannot be settled by static inspection on this machine:

1. **PLAN-141, cross-platform testing:** requires macOS and Linux machines or CI runners. Ledger: `externally_blocked`. The release note's contrary claim (F19) is unproven here.
2. **PLAN-142, GUI performance:** launch, memory, idle CPU, responsiveness and cancellation require a built Qt desktop application, a display session and instrumentation. The planning-core numbers are already measured in `docs/implementation/performance.md`.
3. **PLAN-79.1, OCR:** the built-in engine is a Windows runtime API. Verification on macOS/Linux requires an installed external OCR engine.
4. **PLAN-97, accessibility:** screen-reader and high-contrast verification require the actual Qt UI and assistive tooling.
5. **PLAN-98, localization:** runtime RTL and locale behavior requires built `.qm` catalogs and a GUI session.
6. **PLAN-143 numbers:** the benchmark report is from one machine (`Intel Core Ultra 7 255H`, Windows 11) and several rows are single samples. The tiers exist (verified), but the numbers are environment-specific.

---

## 4. Verdict

The integrated application is substantially implemented: the ten engine systems, the academic and decision models, the scheduling pipeline, coordination and persistence are real code with tests, and the corpus is broad. The focus areas in this audit are, with one exception (benchmark tiers), still **partial**: each has a concrete missing integration or an unverified claim, and the evidence for that is in the code, not only in the ledger.

The most important result is not the count of partial areas. It is that **the certification record no longer matches the tree** (F1). Several limitations that the certifier reports have been closed in code since they were written, while the code that closed them has not been re-verified. The 43 certification findings therefore overstate some gaps and undersell others. Two genuine integration gaps stand out independently of that: an allocation can be shown to the user without a schedulability check (F2), and spacing preferences are displayed but not enforced (F3).

This audit does **not** establish that the product meets the "Mature public release" milestone, that it is cross-platform verified, or that its GUI performance targets are met. Those remain open and are partly environment-dependent.

**Recommended next step:** refresh the ledger from the current tree, run the test suite and certifier, then fix F2 and F3 before re-certifying.
