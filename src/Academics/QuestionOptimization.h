#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

using QuestionId = core::StrongId<struct QuestionTag>;

// One independently workable part of an assignment. Everything the decision
// model is allowed to consider is declared here; nothing is inferred from a
// question number.
struct AssessmentComponent {
    QuestionId id;
    std::string label;

    double points{0.0};
    core::Duration estimatedTime;
    // Components that must be finished before this one can be worked on.
    std::vector<QuestionId> dependsOn;

    // Only set when a success probability is actually estimable. An absent
    // likelihood is treated as "assume the work succeeds", never as 0.
    std::optional<double> successLikelihood;
    double learningValue{0.0};

    // A required component must be complete before the assignment can be
    // submitted. The optimizer never silently drops one.
    bool requiredForSubmission{false};
    // Time spent checking/correcting after the component is answered.
    core::Duration verificationEffort;

    bool partiallyCompletable{true};
};

enum class ComponentState { NotStarted, PartiallyDone, Done };

struct ComponentProgress {
    QuestionId id;
    ComponentState state{ComponentState::NotStarted};
    // 0..1 of the component's work already done. Ignored for Done, which is 1.
    double completedFraction{0.0};
};

struct QuestionOptimizationRequest {
    std::vector<AssessmentComponent> components;
    std::vector<ComponentProgress> progress;
    core::Duration timeBudget;
    // When true, an alternative may spend the remaining time on a fraction of
    // another component. It is always reported as partial.
    bool includePartialCompletion{true};
};

struct ComponentSelection {
    QuestionId id;
    // Fraction of the *remaining* work planned in this alternative.
    double plannedFraction{1.0};
    core::Duration time;
    double expectedPoints{0.0};
    double learningValue{0.0};
    bool completesComponent{false};
    bool fulfillsRequirement{false};
};

struct QuestionOptimizationAlternative {
    std::vector<ComponentSelection> selections;
    core::Duration timeUsed;
    double expectedPoints{0.0};
    double learningValue{0.0};

    // Required components that remain incomplete after this alternative.
    std::vector<QuestionId> requiredLeftUndone;
    // All required components are complete. The optimizer still never submits
    // anything on the user's behalf.
    bool submissionReady{false};
    bool autoSubmits{false};
    std::string rationale;
};

struct QuestionOptimizationResult {
    // Most valuable first, at most a handful of distinct alternatives.
    std::vector<QuestionOptimizationAlternative> alternatives;
    // Required components no feasible alternative within the budget completes.
    std::vector<QuestionId> unavoidableGaps;
    bool anyFeasible{false};
    // True when the exact subset search was used; false means the greedy
    // fallback for very large assignments.
    bool exactSearch{false};
};

// Enumerates feasible, valuable combinations of components for a time budget.
// Dependencies are respected, required components are always reported, and
// partial completion is offered as an explicit alternative. It never submits
// work or suggests bypassing a requirement.
[[nodiscard]] core::Result<QuestionOptimizationResult> optimizeQuestionWork(
    const QuestionOptimizationRequest& request);

} // namespace equilorien::academics
