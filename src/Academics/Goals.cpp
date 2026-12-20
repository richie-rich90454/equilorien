#include "Academics/Goals.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace equilorien::academics {
namespace {

const CourseOutlook* findOutlook(const std::vector<CourseOutlook>& outlooks, const std::string& courseId)
{
    for (const CourseOutlook& outlook : outlooks) {
        if (outlook.courseId == courseId) {
            return &outlook;
        }
    }
    return nullptr;
}

double meanProjected(const std::vector<CourseOutlook>& outlooks)
{
    if (outlooks.empty()) {
        return 0.0;
    }
    double total = 0.0;
    for (const CourseOutlook& outlook : outlooks) {
        total += outlook.projectedPercent;
    }
    return total / static_cast<double>(outlooks.size());
}

double effectiveImportance(const CourseGoal& goal, const AcademicGoalSet& set, const CourseOutlook* outlook)
{
    if (goal.importance && *goal.importance > 0.0) {
        return *goal.importance;
    }
    if (set.creditWeighted && outlook != nullptr && outlook->creditHours > 0.0) {
        return outlook->creditHours;
    }
    return set.defaultImportance > 0.0 ? set.defaultImportance : 1.0;
}

} // namespace

const char* toString(CourseGoalType type)
{
    switch (type) {
    case CourseGoalType::MaintainAtLeast: return "maintain-at-least";
    case CourseGoalType::AvoidBelow: return "avoid-below";
    case CourseGoalType::Prioritize: return "prioritize";
    case CourseGoalType::Maximize: return "maximize";
    case CourseGoalType::MarginAboveThreshold: return "margin-above-threshold";
    case CourseGoalType::Balance: return "balance";
    case CourseGoalType::Lexicographic: return "lexicographic";
    }
    return "unknown";
}

std::vector<GoalEvaluation> evaluateGoals(const AcademicGoalSet& set,
                                          const std::vector<CourseOutlook>& outlooks)
{
    const double mean = meanProjected(outlooks);
    std::vector<GoalEvaluation> evaluations;
    evaluations.reserve(set.goals.size());

    for (const CourseGoal& goal : set.goals) {
        GoalEvaluation evaluation;
        evaluation.courseId = goal.courseId;
        evaluation.type = goal.type;
        evaluation.priorityRank = goal.priorityRank;
        evaluation.guaranteed = false;

        const CourseOutlook* outlook = findOutlook(outlooks, goal.courseId);
        evaluation.importance = effectiveImportance(goal, set, outlook);

        if (outlook == nullptr) {
            evaluation.satisfied = false;
            evaluation.score = 0.0;
            evaluation.rationale = "no grade outlook for this course; not assumed";
            evaluations.push_back(std::move(evaluation));
            continue;
        }
        const double projected = outlook->projectedPercent;
        const double required = goal.threshold.value_or(outlook->targetPercent.value_or(0.0));

        switch (goal.type) {
        case CourseGoalType::MaintainAtLeast:
            evaluation.requiredPercent = required;
            evaluation.margin = projected - required;
            evaluation.shortfall = std::max(0.0, required - projected);
            evaluation.satisfied = projected >= required;
            evaluation.score = evaluation.margin;
            evaluation.rationale = evaluation.satisfied
                ? "at or above the maintained threshold"
                : "below the threshold that must be maintained";
            break;
        case CourseGoalType::AvoidBelow:
            evaluation.requiredPercent = required;
            evaluation.margin = projected - required;
            evaluation.shortfall = std::max(0.0, required - projected);
            evaluation.satisfied = projected >= required;
            // Falling below is penalized twice as strongly as the equivalent margin.
            evaluation.score = evaluation.margin >= 0.0 ? evaluation.margin : 2.0 * evaluation.margin;
            evaluation.rationale = evaluation.satisfied
                ? "clear of the avoided threshold"
                : "inside the avoided range below the threshold";
            break;
        case CourseGoalType::Prioritize:
            if (required > 0.0) {
                evaluation.requiredPercent = required;
                evaluation.margin = projected - required;
                evaluation.shortfall = std::max(0.0, required - projected);
            }
            evaluation.satisfied = !evaluation.requiredPercent || projected >= required;
            evaluation.score = evaluation.importance * projected;
            evaluation.rationale = "weighted by declared course importance";
            break;
        case CourseGoalType::Maximize:
            if (required > 0.0) {
                evaluation.requiredPercent = required;
                evaluation.margin = projected - required;
                evaluation.shortfall = std::max(0.0, required - projected);
            }
            evaluation.satisfied = !evaluation.requiredPercent || projected >= required;
            evaluation.score = projected;
            evaluation.rationale = "maximize the course grade";
            break;
        case CourseGoalType::MarginAboveThreshold: {
            const double wanted = required + goal.margin;
            evaluation.requiredPercent = wanted;
            evaluation.margin = projected - wanted;
            evaluation.shortfall = std::max(0.0, wanted - projected);
            evaluation.satisfied = projected >= wanted;
            evaluation.score = evaluation.margin;
            evaluation.rationale = evaluation.satisfied
                ? "keeps the requested margin above the threshold"
                : "inside the requested margin above the threshold";
            break;
        }
        case CourseGoalType::Balance: {
            const double deviation = std::fabs(projected - mean);
            evaluation.margin = goal.margin - deviation;
            evaluation.shortfall = std::max(0.0, deviation - goal.margin);
            evaluation.satisfied = deviation <= goal.margin;
            evaluation.score = -deviation;
            evaluation.rationale = "distance from the mean of all course projections";
            break;
        }
        case CourseGoalType::Lexicographic:
            if (required > 0.0) {
                evaluation.requiredPercent = required;
                evaluation.margin = projected - required;
                evaluation.shortfall = std::max(0.0, required - projected);
            }
            evaluation.satisfied = !evaluation.requiredPercent || projected >= required;
            evaluation.score = projected;
            evaluation.rationale = "compared in priority order";
            break;
        }

        if (outlook->targetPercent) {
            evaluation.rationale += "; target " + std::to_string(*outlook->targetPercent)
                + " is an objective, not a guarantee";
        }
        evaluations.push_back(std::move(evaluation));
    }
    return evaluations;
}

double weightedGoalScore(const std::vector<GoalEvaluation>& evaluations)
{
    double weighted = 0.0;
    double total = 0.0;
    for (const GoalEvaluation& evaluation : evaluations) {
        weighted += evaluation.importance * evaluation.score;
        total += evaluation.importance;
    }
    return total > 0.0 ? weighted / total : 0.0;
}

bool lexicographicGoalOrder(const std::vector<GoalEvaluation>& candidate,
                            const std::vector<GoalEvaluation>& incumbent)
{
    const std::size_t size = std::min(candidate.size(), incumbent.size());
    std::vector<std::size_t> order(size);
    for (std::size_t i = 0; i < size; ++i) {
        order[i] = i;
    }
    // Lower priority rank first; goals without a rank keep declaration order
    // after the explicitly ranked ones.
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const int rankA = candidate[a].priorityRank.value_or(1000000);
        const int rankB = candidate[b].priorityRank.value_or(1000000);
        return rankA < rankB;
    });
    for (const std::size_t index : order) {
        if (candidate[index].score > incumbent[index].score) {
            return true;
        }
        if (candidate[index].score < incumbent[index].score) {
            return false;
        }
    }
    return false;
}

} // namespace equilorien::academics
