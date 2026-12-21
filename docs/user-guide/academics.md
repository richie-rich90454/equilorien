# Academics

The Academics workspace holds courses, grading policies, recorded results, projections, preparation planning and academic goals. Its banner states the rule the whole page follows: **recorded results are facts; projections, sensitivity and simulations are estimates and are labeled separately.**

The page has nine tabs: Courses, Grading, Assessments, Sensitivity, Simulator, Preparation, Goals & topics, Preferences and Counterfactuals.

## Recorded results versus projections

| Quantity | Meaning |
| --- | --- |
| **Current / recorded grade** | Calculated from results that were actually recorded. A fact about stored data. |
| **Projected grade** | What the stored policy implies under assumptions about future results. An estimate. |
| **Goal** | Your target or minimum, not a guarantee. |
| **Simulated grade** | A hypothetical result in the simulator. It never changes recorded grades or the real plan. |

Where a value is unknown the tables show "Not available", never zero.

## Courses

Three tiles summarize the loaded courses:

- how many courses have a projection,
- how many have a goal,
- how many have a recorded grade.

The course table lists **Course**, **Title**, **Current**, **Projected** and **Goal**, with "Not available" for missing values. With no courses it says so and points to opening a workspace.

## Grading

- Choose a course.
- **Grading categories** lists each category's name, weight and how many lowest scores are dropped.
- **Recorded results** lists each recorded assessment, its category, score and due date. The header says these are recorded facts, not projections. The per-result weight column currently shows "Not available", because no individual result weight is exposed by the workspace interface.

When a course has no stored policy, the table explains whether no policy exists or the policy simply has no weighted categories.

## Assessments

This tab lists upcoming assessments from the workspace schedule; nothing is inferred. Columns are **Assessment**, **Date**, **Time** and **Duration**. In the current build Time and Duration read "Not available" for every row, because the workspace data model does not expose them to the page.

## Sensitivity

Choose a course to see, per recorded assessment:

- **Change per point** - percentage points of course grade per one point of assessment score.
- **Effective weight** - the assessment's effective share of the course grade, when it can be computed.
- **Method** - "Exact effective weight" for linear policies, or "Re-evaluated (nonlinear policy)" when the grading engine had to recompute the configured policy (for example with dropped scores, replacement or conditional rules).

The bar chart plots the same deltas. Sensitivity is a model-based estimate, not a recorded fact, and the page says so.

## Simulator

The simulator answers "what would my grade be if I scored X on a Y%-weighted item?":

1. Choose a course.
2. Enter a hypothetical score (0-100%) and weight (0-100%).
3. Press **Calculate**.

The course's stored grading policy is evaluated with the hypothetical entry added; nothing is written. The result shows the simulated grade and, when available, the recorded current grade. Controls are disabled until the selected course has a grading policy, with the tooltip "A grading policy from the workspace is required."

## Preparation

This tab combines two related tools.

### Validated preparation plan

Set **Available time** (0-1440 minutes), an **Objective**, and a **Curve** family (Linear, Diminishing returns or Threshold), then press **Run validated plan**.

- The curve family is a shape assumption for how study time maps to score. The selector offers only Linear, Diminishing returns and Threshold; control-point curves need explicit points and are not offered here.
- The run allocates time, places sessions in your calendar, validates the result independently and revises it if needed. It is not an allocation alone.
- When a background job runner is available, the run happens off the GUI thread with a progress bar and **Cancel**. Otherwise it runs synchronously and only the result appears.
- The verdict line reports the validation verdict, objective, feasibility, whether the plan is executable, and how many revisions occurred.
- Tables show the allocation per assessment (allocated minutes, score before and after, course-grade points, next marginal), the sessions that were placed in the calendar, and any minutes that could not be placed.
- The notes panel collects status, preparation actions, relevant learning topics, academic consequences, residual risk, recovery opportunities, suggested session placement, sensitivity, explicit sacrifices, missing information, assumptions, validator issues and alternative allocations.

### Marginal-benefit simulator

Move the budget slider or enter minutes. The page re-solves the same formulation at several budgets (debounced by a quarter second) and shows:

- the solved frontier as a curve and a table (**Budget**, **Objective**, **Allocated**, **Next marginal**),
- the next 15 minutes' worth for each assessment.

A sweep for an old budget is cancelled when you move the slider again.

## Goals & topics

### Course goals

Enter a course, target grade, minimum grade, importance (0-1) and a mode:

- **Target** - a goal to aim for.
- **Minimum** - a floor you do not want to fall below.
- **Lexicographic** - an ordered priority that is protected before lower-priority objectives.

Save or clear the goal; the table lists all stored goals. A target is an objective, not a guarantee.

### Topic mastery and shared preparation

Record mastery for a topic within a course. The mastery table lists course, topic, mastery and when it was observed. **Shared topics** lists topics used by several courses with the lowest mastery among them: a preparation session on a shared topic counts once, not once per assessment.

### Preparation spacing

Configure the shortest and longest session, the gap between sessions and sessions per day. **Save spacing** stores it; **Preview placement** shows how the current budget would be split. Six short sessions are not assumed equivalent to one long one; these limits decide the split.

## Preferences

This tab records preferences as concrete choices rather than abstract weights.

- **What would you prefer?** shows a pairwise question with its consequence. Choose **Prefer the first**, **Prefer the second** or **Indifferent**. The statement is recorded as permanent.
- **Minimum acceptable outcome** - protect a minimum percentage on an assessment (scope: term).
- **Protected allocation** - protect a number of minutes (scope: week).
- **Recorded preferences** lists everything stored, with kind, scope, subject or choice and value. **Remove selected** deletes one.

A recorded choice selects the matching objective in later planning.

## Counterfactuals

A structured "what if" analysis over the planning pipeline. No language model is involved; each question is a declared operation.

Choose a question:

1. What if I give more time?
2. What do I lose by postponing?
3. Smallest time that resolves the conflict
4. Which responsibility changes the outcome most?
5. Can I reach the target without sacrificing a protected window?
6. How much workload is unavoidable?

Fields enable depending on the question: **Assessment**, **Amount**, **Target objective**, and **Protected window** (id, from, to). Press **Run analysis**.

The result reports the conclusion, whether it was answered, whether it is feasible, the baseline and alternative objective values and their difference. The evidence box lists the facts behind the answer.

## Why controls are disabled

- Simulator fields and **Calculate** require a stored grading policy for the course.
- Preparation, frontier and counterfactual actions require an open, writable workspace and the relevant academic data.
- The **Cancel** button and progress bar only do something while a background job is actually running.
