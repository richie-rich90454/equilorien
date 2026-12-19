# ADR 0002: Semantic quantities and availability

## Status
Accepted.

## Context
Planner bugs usually come from mixing quantities that look like numbers:
percentages with percentage points, efforts with elapsed time, deadlines with
target dates, importance ratings with probabilities. A second class of bug
comes from treating missing information as zero.

## Decision
- Distinct value types for distinct meanings: `Percentage`,
  `PercentagePoints`, `Probability`, `Score`, `Weight`, `Money`, `Duration`.
  They do not convert into each other implicitly.
- `Metric<T>` stores an optional value together with an `Availability`
  (`Known`, `Estimated`, `Defaulted`, `Derived`, `Unknown`, `NotApplicable`)
  and `Provenance` (source, author, observation time, model version,
  override). `Unknown` has no value; it is not `0`.
- Ordinal classifications (`Ordinal`) are preferences or labels and never
  become probabilities.
- Intervals stay intervals. Converting them into a distribution requires an
  explicit, justified model.
- Grade answers are separate types (`CurrentGrade`, `ProjectedGrade`,
  `ExpectedGrade`, `PotentialGrade`, `MaximumAttainableGrade`, `TargetGrade`,
  `RequiredScore`, `GradeSensitivity`) so they cannot be substituted for one
  another.

## Consequences
Models must state their assumptions when they fill a default, and the UI can
display "unknown" honestly. Tests assert that unknown stays distinguishable
from zero.
