#pragma once

#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

// Per-course academic objectives. They are preferences and constraints on a
// grade vector, not promises about a final grade.
enum class CourseGoalType {
    // Keep the course at or above a threshold.
    MaintainAtLeast,
    // Treat falling below a threshold as a failure worth avoiding.
    AvoidBelow,
    // Spend effort on this course because it matters more.
    Prioritize,
    // Simply maximize the course grade.
    Maximize,
    // Stay a margin above a threshold.
    MarginAboveThreshold,
    // Keep courses close together.
    Balance,
    // Ordered by priorityRank, first objective that differs decides.
    Lexicographic
};

[[nodiscard]] const char* toString(CourseGoalType type);

struct CourseGoal {
    std::string courseId;
    CourseGoalType type{CourseGoalType::MaintainAtLeast};
    std::optional<double> threshold;
    // Used as a tolerance by Balance and as extra distance by MarginAboveThreshold.
    double margin{0.0};
    // Per-course significance. Absent falls back to the goal set's default, or
    // to credit hours when the set is credit-weighted.
    std::optional<double> importance;
    // Lower rank is more important for Lexicographic goals.
    std::optional<int> priorityRank;
};

struct CourseOutlook {
    std::string courseId;
    double currentPercent{0.0};
    double projectedPercent{0.0};
    std::optional<double> targetPercent;
    double creditHours{0.0};
};

struct GoalEvaluation {
    std::string courseId;
    CourseGoalType type{CourseGoalType::MaintainAtLeast};
    bool satisfied{false};
    // The grade the goal asks for, when it has one.
    std::optional<double> requiredPercent;
    // projected - required (negative means shortfall).
    double margin{0.0};
    double shortfall{0.0};
    double score{0.0};
    double importance{1.0};
    std::optional<int> priorityRank;
    // A target grade is never presented as guaranteed.
    bool guaranteed{false};
    std::string rationale;
};

struct AcademicGoalSet {
    std::vector<CourseGoal> goals;
    double defaultImportance{1.0};
    // When true and a goal has no explicit importance, credit hours are used.
    bool creditWeighted{false};
};

// Evaluates every goal against the outlooks. A course without an outlook is
// reported as unsatisfied and unknown rather than assumed to have a grade.
[[nodiscard]] std::vector<GoalEvaluation> evaluateGoals(const AcademicGoalSet& set,
                                                        const std::vector<CourseOutlook>& outlooks);

// Importance-weighted mean of the goal scores, or 0 when there are no goals.
[[nodiscard]] double weightedGoalScore(const std::vector<GoalEvaluation>& evaluations);

// True when `candidate` is strictly better in the lexicographic order defined
// by the goals' priority ranks (lower rank first).
[[nodiscard]] bool lexicographicGoalOrder(const std::vector<GoalEvaluation>& candidate,
                                         const std::vector<GoalEvaluation>& incumbent);

} // namespace equilorien::academics
