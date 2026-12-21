# Adding a solver

Solvers are plain functions over value types. They never touch the UI, the
database or a global, and they report what they actually achieved.

## The contract

Every solver result carries `core::SolverStatus` (`src/Core/Types.h`). The
meaning, from ADR 0003 (`docs/architecture/adr-0003-solver-status.md`):

| Status | Meaning |
|---|---|
| `ProvenOptimal` | Optimal for the specified model and assumptions. |
| `FeasibleWithBound` | Feasible, with an established bound on the gap. |
| `FeasibleHeuristic` | Feasible, no optimality claim. |
| `Infeasible` | Infeasibility was proven. |
| `NoFeasibleWithinLimit` | Search stopped without a feasible plan. **Not** a proof of infeasibility. |
| `Cancelled` | The user cancelled. |
| `InvalidInput` | The input was rejected. |
| `Stale` | Computed from an outdated state; must not be applied. |

Rules that the code and tests enforce:

- Never report a heuristic result as optimal. The greedy allocator returns
  `ProvenOptimal` only after verifying non-increasing marginal benefits;
  otherwise it returns `FeasibleHeuristic`. The dynamic program claims
  `ProvenOptimal` only for the modeled separable discrete problem.
- "Found nothing" is not "nothing exists". Use `NoFeasibleWithinLimit`, not
  `Infeasible`, unless infeasibility is actually proven.
- A result remembers the source revision it was computed from. `Revisioned<T>`
  and `isStale` in `src/Scheduling/SolverBudget.h` make a result from an older
  revision visible as stale instead of letting it overwrite newer state.
- The solver is not its own authority. Schedules are checked by
  `scheduling::validatePlan(input, plan)` (`src/Scheduling/Validator.h`) before
  they are offered as executable, and the pipeline sets `executable` only when
  validation has no errors.

## Budget and cancellation

`src/Scheduling/SolverBudget.h` defines the shared budget type:

- `SolverMode` (`Immediate`, `Interactive`, `Extended`, `Thorough`,
  `Reference`) sets default iteration and node limits through `forMode`.
- `deadline` is an optional wall-clock cutoff; `expiredAt(now)` checks it.
- `CancellationToken` wraps either a C++20 `stop_token` or a shared
  `std::atomic_bool`, so another thread can cancel without joining.
- `progress` is an optional callback; `report()` invokes it.
- `maxIterations` / `maxNodes` override the mode defaults when non-zero.
- `BestCandidate<Candidate>` keeps the best result seen so far, so a cancelled
  or exhausted run still returns its best validated candidate rather than
  nothing.

Check cancellation and the deadline at loop boundaries, and return the best
partial result with an honest status. Never kill a thread and never pretend a
partial run finished.

## Where the solvers live

| Area | Files | Entry points |
|---|---|---|
| Allocation | `src/Allocation/Allocator.h`, `MarginalAllocator.cpp`, `DynamicProgram.cpp`, `GroupedAllocator.cpp` | `solveMarginal`, `solveDynamicProgram`, `solveGroupedMarginal`, `solveGroupedDynamicProgram` |
| Scheduling | `src/Scheduling/Scheduler.{h,cpp}`, `LocalSearch.{h,cpp}`, `Repair.{h,cpp}` | `buildSchedule` (greedy and budgeted), `improveSchedule`, repair APIs |
| Scheduling validation | `src/Scheduling/Validator.{h,cpp}` | `validatePlan` |
| Coordination | `src/Coordination/Matching.{h,cpp}`, `BranchAndBound.{h,cpp}` | min-cost matching, bounded search |

Allocation results are `AllocationResult` (`src/Allocation/Types.h`): entries,
group entries, `objectiveValue`, `status`, `statusDetail`, `unallocated` and the
`valueFunction` (objective as a function of budget, taken from the DP table when
available).

## Adding one

1. **Declare it** in the module header next to the existing solvers, with a
   comment stating exactly what it is exact for and what it does not model.
2. **Implement it** in the module's `.cpp` (new files must be added to that
   module's `CMakeLists.txt`). Validate the input first (`validateProblem` for
   allocation) and return `InvalidInput` rather than assuming.
3. **Scale it with the budget.** Accept `SolverBudget` if the search can be
   long, honor cancellation and the deadline, and report progress.
4. **Keep the result honest.** Set the status from what was proven, and put the
   reason in `statusDetail` / `explanation`.

## Tests and a reference fixture

Every solver needs more than a smoke test:

- **Unit tests** with the dependency-free harness (`tests/TestHarness.h`) in
  `tests/<Module>/`, registered as one executable in that directory's
  `CMakeLists.txt` and one `add_test`.
- **A reference fixture** computed independently of the implementation: a
  hand calculation, a specification example, or exhaustive enumeration. For
  allocation, `tests/Allocation/ExactnessTests.cpp` compares the exact dynamic
  programs against brute force on small instances, and
  `tests/Allocation/main.cpp` keeps the specification's permanent example
  (150 minutes -> 4.85 combined grade points, Chemistry 60, History 75,
  English 15, Calculus 0; 195 minutes -> 5.56 with a next 15-minute block worth
  0.18).
- **Property tests** with a fixed seed (see `tests/Allocation/properties.cpp`),
  for invariants such as "the exact solver is never worse than the greedy one",
  budget monotonicity, determinism and non-increasing marginal benefits.
- **Validation** for anything that produces a plan: assert
  `validatePlan` has no errors, and assert the status, not only the objective
  value.
- **Corpus scenarios** (`tests/Corpus`) when the solver participates in a
  cross-module scenario. The manifest records the family, assumptions,
  invariants and an optional independently computed reference.

```sh
ctest --test-dir build -R "allocation|scheduling|corpus" --output-on-failure
```
