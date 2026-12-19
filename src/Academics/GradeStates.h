#pragma once

#include <optional>

namespace equilorien::academics {

// A grade is a percentage of the course's total weight (0..100, and above 100
// only when extra credit applies). Each kind of grade answer is a distinct
// type: a projected grade can never be passed where a current grade is
// expected, and "not available" is represented by an empty value rather than
// by zero.
template <typename Tag>
class GradeValue {
public:
    GradeValue() = default;
    explicit GradeValue(double percent) : percent_(percent) {}

    [[nodiscard]] static GradeValue unavailable() { return GradeValue{}; }

    [[nodiscard]] bool available() const noexcept { return percent_.has_value(); }
    [[nodiscard]] std::optional<double> value() const noexcept { return percent_; }
    [[nodiscard]] double percentOr(double fallback) const noexcept { return percent_.value_or(fallback); }

private:
    std::optional<double> percent_;
};

using CurrentGrade = GradeValue<struct CurrentGradeTag>;
using ProjectedGrade = GradeValue<struct ProjectedGradeTag>;
using ExpectedGrade = GradeValue<struct ExpectedGradeTag>;
using PotentialGrade = GradeValue<struct PotentialGradeTag>;
using MaximumAttainableGrade = GradeValue<struct MaximumAttainableGradeTag>;
using TargetGrade = GradeValue<struct TargetGradeTag>;

// The uniform score a learner still has to average on outstanding work to
// reach a target. attainable is false when no score up to the maximum reaches
// it; neededPercent is then empty.
struct RequiredScore {
    std::optional<double> neededPercent;
    bool attainable{false};
};

// How much the final grade moves per one percentage point of an assessment.
// Linear policies have an exact effective weight; nonlinear policies only
// report the re-evaluated delta.
struct GradeSensitivity {
    double deltaPercent{0.0};
    bool nonlinear{false};
    std::optional<double> effectiveWeight;
};

} // namespace equilorien::academics
