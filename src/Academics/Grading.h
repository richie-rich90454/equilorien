#pragma once

#include "Academics/Entities.h"
#include "Academics/GradeStates.h"
#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::academics {

// The state of one assessment's score. Missing is deliberately separate from
// Ungraded, and Exempt from both: an exempt assessment is not a zero.
enum class ScoreStatus {
    Graded,
    Ungraded,
    Missing,
    Exempt,
    NotYetDue,
    Projected
};

// How several entries inside one category combine.
enum class EntryAggregation {
    EqualWeight,
    TotalPoints,
    WeightedByEntryWeight
};

// What a Missing entry does. Exclude keeps it out; CountAsZero is an explicit
// decision, never a silent default.
enum class MissingPolicy {
    Exclude,
    CountAsZero,
    Project
};

// What outstanding (ungraded / not yet due) entries do in the projected grade.
enum class UngradedPolicy {
    Exclude,
    CountAsZero,
    ProjectFromAverage,
    ProjectFromExpected
};

// What an empty category does. Ignore removes it from the normalisation;
// the other choices keep its weight and assign an explicit value.
enum class UnpopulatedCategoryPolicy {
    Ignore,
    CountAsZero,
    ProjectFromCourseAverage,
    ProjectFromExpected
};

enum class RoundingMode {
    None,
    HalfUp,
    HalfEven,
    Floor,
    Ceiling,
    TowardZero
};

struct RoundingPolicy {
    RoundingMode mode{RoundingMode::None};
    // Grade is rounded to a multiple of this increment (e.g. 0.1, 0.5, 1).
    double increment{1.0};
};

enum class GradingKind {
    TotalPoints,
    EqualWeight,
    WeightedCategories,
    IndividuallyWeighted,
    MajorMinor,
    StandardsBased,
    CustomFormula
};

// A node of the category tree. Entries attach to leaves only; nested
// categories are supported to any depth.
struct CategoryNode {
    std::string name;
    core::Weight weight;
    std::vector<CategoryNode> children;
    std::optional<int> dropLowest;
};

struct StandardDefinition {
    std::string name;
    core::Weight weight;
};

struct ProficiencyLevel {
    std::string name;
    double minimumPercent{0.0};
};

struct StandardsBasedPolicy {
    std::vector<StandardDefinition> standards;
    std::vector<ProficiencyLevel> proficiencyLevels;
};

// Names a variable of the custom formula and the category average it reads.
struct FormulaComponent {
    std::string name;
    std::vector<std::string> categoryPath;
};

struct GradingPolicy {
    GradingKind kind{GradingKind::TotalPoints};
    EntryAggregation entryAggregation{EntryAggregation::EqualWeight};
    MissingPolicy missingPolicy{MissingPolicy::Exclude};
    UngradedPolicy ungradedPolicy{UngradedPolicy::Exclude};
    UnpopulatedCategoryPolicy unpopulatedPolicy{UnpopulatedCategoryPolicy::Ignore};
    RoundingPolicy rounding;

    std::optional<int> dropLowestGlobal;
    std::vector<CategoryNode> categories;

    double majorWeight{0.7};
    double minorWeight{0.3};

    StandardsBasedPolicy standards;

    std::string formula;
    std::vector<FormulaComponent> formulaComponents;
};

struct GradeEntry {
    AssessmentId assessmentId;
    std::string title;
    std::vector<std::string> categoryPath;
    std::string standard;

    AssessmentClassification classification{AssessmentClassification::Major};
    double score{0.0};
    double maxScore{100.0};
    core::Weight weight;
    ScoreStatus status{ScoreStatus::Ungraded};
    std::optional<core::Instant> dueAt;
    bool extraCredit{false};

    std::optional<double> expectedPercent;
    std::optional<double> ceilingPercent;
    // Recovery results applied before grading: an explicit replacement and a
    // retake cap. Neither is inferred from the raw score.
    std::optional<double> replacedPercent;
    std::optional<double> capPercent;
    std::optional<double> targetPercent;
};

struct CourseGradebook {
    CourseId courseId;
    GradingPolicy policy;
    std::vector<GradeEntry> entries;
    std::optional<double> targetPercent;
};

// The standards-based representation: one score per standard plus the
// overall grade and the highest proficiency level reached.
struct StandardsGrade {
    std::vector<std::pair<std::string, double>> standardScores;
    double overallPercent{0.0};
    std::optional<std::string> proficiencyLevel;
};

struct GradeEvaluation {
    CurrentGrade current;
    ProjectedGrade projected;
    ExpectedGrade expected;
    PotentialGrade potential;
    MaximumAttainableGrade maximumAttainable;

    std::optional<TargetGrade> target;
    std::optional<RequiredScore> requiredScore;
    std::optional<StandardsGrade> standards;

    std::size_t gradedCount{0};
    std::size_t ungradedCount{0};
    std::size_t missingCount{0};
    std::size_t exemptCount{0};
    std::size_t notYetDueCount{0};
    // Entries that had to be assumed to build the projected grade.
    std::size_t projectedCount{0};
};

[[nodiscard]] core::Result<GradeEvaluation> evaluateGradebook(
    const CourseGradebook& book,
    std::optional<core::Instant> now = std::nullopt);

// Re-evaluates the whole policy with one entry perturbed. Linear policies also
// report the exact effective weight; nonlinear ones only the delta.
[[nodiscard]] core::Result<GradeSensitivity> evaluateSensitivity(
    const CourseGradebook& book, std::size_t entryIndex, double deltaPercent = 1.0,
    std::optional<core::Instant> now = std::nullopt);

[[nodiscard]] core::Result<StandardsGrade> evaluateStandards(const StandardsBasedPolicy& policy,
                                                             const std::vector<GradeEntry>& entries);

// A policy is linear when drops, projections and score rewriting are absent
// and the kind is a plain weighted average.
[[nodiscard]] bool isLinearPolicy(const GradingPolicy& policy);

[[nodiscard]] double applyRounding(double value, const RoundingPolicy& policy);

} // namespace equilorien::academics
