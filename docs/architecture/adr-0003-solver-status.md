# ADR 0003: Report solution quality honestly

## Status
Accepted.

## Context
Optimization results can be exact, bounded, heuristic, infeasible, cut short by
a search limit, cancelled or stale. Presenting all of them the same way would
mislead the user, and treating "the heuristic found nothing" as proof that
nothing exists would be a factual error.

## Decision
Every solver returns `core::SolverStatus`:

| Status | Meaning |
|---|---|
| `ProvenOptimal` | Optimal for the specified model and assumptions. |
| `FeasibleWithBound` | Feasible, with an established bound on the gap. |
| `FeasibleHeuristic` | Feasible, no optimality claim. |
| `Infeasible` | Infeasibility was proven. |
| `NoFeasibleWithinLimit` | The search stopped without finding a feasible plan; this is not a proof. |
| `Cancelled` | The user cancelled. |
| `InvalidInput` | The input was rejected. |
| `Stale` | The result was computed from an outdated state and must not be applied. |

In addition:

- The greedy allocator reports `ProvenOptimal` only when marginal benefits are
  verified non-increasing; otherwise it reports `FeasibleHeuristic`.
- The dynamic program reports `ProvenOptimal` only for the modeled separable
  discrete problem, and `NoFeasibleWithinLimit` when its state space would
  exceed the configured limit.
- Generated schedules are checked by an independent validator. The solver is
  never the only authority on its own output.

## Consequences
The user can distinguish "this is the best plan" from "this is the best plan the
search found". Tests assert the status, not just an objective value.
