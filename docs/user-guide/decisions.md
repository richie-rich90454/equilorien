# Decisions

The Decisions workspace compares your responsibilities and shows what another unit of effort would buy. Its banner draws the line the page keeps: **factual values come from recorded data; curves, sensitivity and confidence are model-based estimates and say so.**

The page has a comparison table across the top and a two-column analysis area below.

## Comparison

For each responsibility: **Responsibility**, **Urgency**, **Importance**, **Due** and **Basis**. Basis reads "Recorded" - these values come from stored data, and missing urgency or importance is shown as "Not available", not as zero.

## Marginal benefit

This card builds and evaluates a stored **benefit model**.

- Choose a saved model, or press **New** to start one and **Save** to store it. **Delete** removes the selected model after a confirmation that stored curves can no longer be computed from it.
- Parameters:
  - **Points per hour** - the initial rate of benefit.
  - **Linear until (hours)** - how long the rate stays linear before diminishing.
  - **Diminishing factor** - how strongly returns fall after that knee.
  - **Maximum improvement** - the ceiling.
- Choose a **Responsibility** to evaluate. The curve is sampled every 15 minutes over that responsibility's remaining effort.
- The chart's axes are **Effort (minutes)** and **Marginal benefit**, and its series is labeled "Model-based estimate".

The curve needs both a stored model and a responsibility with a recorded effort estimate. Without them the card explains exactly which is missing instead of drawing an invented line. When a curve is computed, the basis text under the chart is supplied by that computation.

## Alternatives

Each stored decision alternative is listed with its run, label, **Score**, **Rank** and **Rationale**. Scores and ranks are shown only when the stored alternative actually has them.

## Opportunity cost

The opportunity-cost engine compares scored alternatives and reports, for each one, the best competing plan it displaces and the cost of choosing it instead.

Two honest limitations are visible on the page:

- It is only as meaningful as the stored scores.
- The evaluator used here is the single highest-scored alternative. It is an exact best response over the supplied alternatives, not a claim that a full planner was run.

With no scored alternatives the table says there is nothing to analyze.

## Sensitivity notes

A short note about what the analysis depends on:

- With no stored benefit model, sensitivity is limited to the recorded scores and no preference weights are stored.
- With a model, the curve is a model-based estimate from it, while the scores in the alternatives table remain factual.

## Missing information

An explicit list of what would improve the analysis, for example: no workspace open, no responsibilities to compare, no saved decision alternatives, no benefit model, no selected responsibility with an effort estimate, and no stored cost estimates or preference weights.

## Confidence

Confidence is reported as **six independent dimensions** - each with a level (high, medium, low or unknown) and a detail - and **deliberately no aggregate percentage**. A single "94% confident" number would hide which part of the analysis is weak.

The table needs a selected responsibility and a benefit model; otherwise it explains that a report cannot be built yet.

## Constraints

For the selected responsibility, each constraint the recommendation was evaluated under is listed with whether it is **Satisfied** or **Not satisfied** and a detail. This is where a hard restriction that shaped the recommendation becomes visible.

## Recovery opportunities

Recovery is defined per course. For each stored recovery policy the table shows the course, the policy (name and description) and the maximum recoverable fraction. Only policies actually stored in the workspace are listed; nothing is assumed.

## Explanation

Choose a level:

- **Concise** - a short statement of the recommendation.
- **Detailed** - the reasoning with its main evidence.
- **Mathematical** - the formulation-level account for advanced users.

All three are renders of the same evidence record: the explanation is never invented after the decision. The text is read-only, and the box explains why it is empty when no responsibility is selected.

## Counterfactuals

Structured "what if" questions (extra time, postponement loss, smallest time to resolve a conflict, most influential responsibility, target without sacrificing a protected window, unavoidable workload) live on the **Academics > Counterfactuals** tab. See [academics.md](academics.md).
