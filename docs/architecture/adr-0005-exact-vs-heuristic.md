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

## Arithmetic precision
The same honesty applies to numbers, not only to algorithms:

- **Exact rational arithmetic** (`Core/Rational.h`, overflow-checked) is used
  where a value is authoritative and small differences change the answer:
  rounding a grade to its published increment, and the per-standard mean.
  Decimal inputs are captured on a fixed decimal grid (`fromDecimal`) so that
  89.995 rounds to 90.00 at a 0.01 increment instead of 89.99.
- **Compensated summation** (Neumaier) is used for weighted aggregates, where
  many small addends would otherwise lose their low bits.
- **Checked integer arithmetic** (`Core/Checked.h`) and saturating `Duration`
  arithmetic keep extreme but valid inputs from wrapping into the opposite sign.
- **Floating point remains appropriate** for predictions, projected and
  expected grades, nonlinear model evaluation, sensitivity estimates and the
  bisection that finds a required score. These are estimates by construction and
  the API already reports them as such (or reports unavailability); they are
  never presented as exact.

Non-finite inputs (NaN, infinities) are rejected at the boundaries of grading,
question optimisation and document import instead of being propagated into a
result.
