# Planning pipeline and counterfactual operations

## Allocation is not scheduling

The allocator decides **how much effort** each assessment deserves. The
scheduler decides **when** that effort happens. A mathematically attractive
allocation that cannot be placed is not a plan, so the two run in a loop and
the result is validated independently of both.

Implementation: `src/Application/PlanningPipeline.{h,cpp}`.

## Pipeline

`runPlanningPipeline(request)` performs:

1. `planPreparation` allocates the available time across assessments by
   expected course-grade improvement (`AcademicPlanner`).
2. Every non-zero allocation becomes a preparation activity with its allocated
   effort, minimum session length, participants, resources and optional hard
   deadline.
3. `scheduling::buildSchedule` places the activities inside the available
   windows, avoiding fixed events, locked entries and hard protected windows.
4. `scheduling::validatePlan` checks the placement independently of the
   scheduler (overlaps, participants, resources, deadlines, session lengths,
   dependencies, buffers, locked commitments, protected time, effort
   consistency, referential integrity).
5. If the placement is incomplete or invalid and the revision budget is not
   exhausted, the allocation request is revised and the loop repeats.

### Revision

For each activity the scheduler could not place, the assessment's maximum
preparation is lowered to the effort that actually fit. The removed work is
recorded in `remaining` with its reason; the budget itself is not inflated.
The loop stops when the placement is complete and valid, when nothing changes,
or when `maxRevisionIterations` is reached.

### Result contract

`PlanningPipelineResult` reports the allocation, the schedule, the validation
report, the solver status, `remaining` work, the number of revisions, an
explanation evidence trace, the model version and a deterministic input
snapshot hash. `executable` is true only when the independent validator
reports no errors - a proposed allocation is never presented as executable
before it has been scheduled and validated. A plan that knowingly leaves work
unfinished keeps `executable` true only insofar as the placed schedule is valid;
the unfinished work is listed in `remaining` and the status is
`no feasible plan within limit` or `infeasible`, never silently hidden.

### Determinism

`planningSnapshotHash` is FNV-1a over a canonical serialization of every input
that can change the result (assessments, curves, weights, budget, increment,
horizon, windows, fixed events, locks, protected windows, deadlines,
participants, resources, minimum session length). Identical inputs and model
version must produce identical plans.

## Counterfactual operations

Implementation: `src/Application/Counterfactual.{h,cpp}`. Each operation is a
declared analysis over the pipeline; no language model is involved.

| Operation | Question | Definition |
| --- | --- | --- |
| `AdditionalTime` | What if X gets 15 more minutes? | Adds the time to X's maximum and to the budget, reruns, reports the objective change and whether the result is executable. |
| `PostponementLoss` | What do I lose by postponing X? | Moves X's declared hard deadline, reruns, reports the objective loss and the additional unplaced minutes. With no deadline the model is unchanged and the answer says so. |
| `MinimumTimeToResolveConflict` | Smallest extra time that resolves the conflict? | Extends the horizon (and availability, when windows are declared) by one increment at a time up to the search limit until the plan is complete and valid. Reports the amount or that the limit was reached. |
| `MostInfluentialResponsibility` | What is most likely to change the outcome? | Gives each assessment one more increment in turn and picks the largest objective gain (ties by id). |
| `TargetWithoutProtectedWindow` | Can I reach the target without sacrificing a protected window? | Runs once with the window protected and once without it; reports the target check and the cost of protection. |
| `UnavoidableWorkload` | How much is genuinely unavoidable? | Work tied to a hard deadline, clipped by free capacity before that deadline. Without deadlines it is explicitly zero and the workload is called optional. |

Every outcome carries the baseline and alternative objectives, the solver
status, an operation-specific amount, a plain-language conclusion and the
evidence lines from the runs it used. A query that cannot be evaluated
(unknown subject or window, invalid baseline) returns `answered = false`
instead of inventing an answer.
