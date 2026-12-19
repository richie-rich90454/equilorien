# Preparation allocation: the 150-minute reference example

This note records the fully specified example from the product specification as
a permanent regression fixture. It is deliberately simplified: independent
assessments, linear grading policies and a separable objective.

## Inputs

Available preparation time: **T = 150 minutes**, in 15-minute blocks.
The objective is to maximize the sum of projected course-grade improvements
across four equally prioritized courses.

| Assessment | Classification | Effective course weight |
|---|---|---|
| Chemistry | Major | 18% |
| Calculus | Minor | 6% |
| English | Minor | 8% |
| History | Major | 20% |

Estimated marginal assessment-score improvements (percentage points) per
15-minute block:

| Block | Chemistry | Calculus | English | History |
|---|---|---|---|---|
| 1 | +4.0 | +4.0 | +6.0 | +3.0 |
| 2 | +3.0 | +2.0 | +2.0 | +3.0 |
| 3 | +2.5 | +1.0 | - | +2.0 |
| 4 | +2.0 | - | - | +2.0 |
| 5 | +1.5 | - | - | +1.5 |
| 6 | +1.0 | - | - | +1.0 |
| 7 | - | - | - | +0.5 |
| 8 | - | - | - | +0.5 |

## Conversion to course-grade points

A block's value is its assessment-score improvement multiplied by the
assessment's effective course weight:

- Chemistry block 1: 4.0 x 0.18 = **0.72**
- English block 1: 6.0 x 0.08 = **0.48**
- History block 1: 3.0 x 0.20 = **0.60**

## Optimal allocation

Because every table's marginal values are non-increasing, the separable
discrete concave problem is solved exactly by taking the ten largest weighted
marginals:

| Rank | Block | Value |
|---|---|---|
| 1 | Chemistry 1 | 0.72 |
| 2 | History 1 | 0.60 |
| 3 | History 2 | 0.60 |
| 4 | Chemistry 2 | 0.54 |
| 5 | English 1 | 0.48 |
| 6 | Chemistry 3 | 0.45 |
| 7 | History 3 | 0.40 |
| 8 | History 4 | 0.40 |
| 9 | Chemistry 4 | 0.36 |
| 10 | History 5 | 0.30 |

Result: **4.85** combined grade points.

| Assessment | Allocation | Contribution |
|---|---|---|
| Chemistry | 60 min | +2.07 |
| History | 75 min | +2.30 |
| English | 15 min | +0.48 |
| Calculus | 0 min | +0.00 |

The 4.85 is the sum of improvements in four separate courses, not a single
overall grade increase.

With 195 minutes, the next three best blocks are Chemistry 5 (0.27), Calculus 1
(0.24) and History 6 (0.20), giving **5.56**; the next 15-minute block is then
worth **0.18** (Chemistry 6).

## Why this is not a universal recommendation

Calculus receives nothing only under these assumptions. Changing its effective
weight, its preparation efficiency, a grade threshold, the user's priorities,
tomorrow's available time, or adding a mandatory minimum changes the problem.
These fixtures exist to pin the mathematics, not to prescribe behavior.
