# ADR 0005: Exact where provable, heuristic where not

## Status
Accepted.

## Context
The specification demands both exact methods for well-structured problems and
practical methods for complex scheduling. Claiming optimality from a heuristic
would be dishonest; refusing to run because a problem is not concave would make
the product unusable.

## Decision
- Separable discrete **concave** allocation: deterministic marginal allocation,
  reported as `ProvenOptimal` only after verifying non-increasing marginals.
- Separable discrete allocation with thresholds or non-concave benefits:
  multiple-choice knapsack dynamic programming, exact for the modeled discrete
  problem, with an explicit state-space limit. Beyond the limit the result is
  `NoFeasibleWithinLimit`, never a silent approximation.
- General scheduling: deterministic constructive greedy with an independent
  validator. Status is `FeasibleHeuristic`, `Infeasible` only when proven, and
  `NoFeasibleWithinLimit` when work remains unplaced.
- Every algorithm documents the assumptions under which it is exact.

## Consequences
The user sees which kind of answer they received. The threshold example
(A needs three blocks before a large payoff) is a permanent test showing why
greedy is not universal: greedy scores 6, the exact solver scores 12.
