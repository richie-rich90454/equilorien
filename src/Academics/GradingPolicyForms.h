#pragma once

#include "Academics/Entities.h"
#include "Academics/Grading.h"
#include "Core/Result.h"
#include "Core/Types.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

// A course grade may itself be an average over academic terms. The weight is
// relative, like every other weight in the grading engine.
struct AcademicTermWeight {
    AcademicTermId term;
    core::Weight weight;
};

struct WeightedAcademicTerms {
    std::vector<AcademicTermWeight> terms;
    // When true, a term's weight is multiplied by the credit hours of the
    // courses inside it; otherwise the declared weights are used as they are.
    bool creditWeighted{false};

    [[nodiscard]] core::Status validate() const;
};

// Combines term grades into one course grade. Missing term grades are an
// error, never silently zero.
[[nodiscard]] core::Result<double> combineTermGrades(
    const WeightedAcademicTerms& terms,
    const std::map<AcademicTermId, double>& termGrades,
    const std::map<AcademicTermId, double>& creditHours = {});

// How several attempts or entries become one score. Retake caps are explicit;
// nothing is capped implicitly.
struct ScoreAveragingPolicy {
    enum class Mode {
        ArithmeticMean,
        WeightedMean,
        BestOf,
        AverageOfAttempts,
        HighestAttempt,
        LatestAttempt,
        Replacement
    };

    Mode mode{Mode::ArithmeticMean};
    // BestOf: how many of the highest scores to keep; 0 keeps all.
    std::size_t bestOfCount{0};
    // WeightedMean and AverageOfAttempts: weights aligned with the scores.
    std::vector<double> attemptWeights;
    std::optional<double> retakeCapPercent;
    // Replacement: keep the latest attempt (true) or the highest (false).
    bool replacementUsesLatest{true};
};

[[nodiscard]] core::Result<double> averageScores(const std::vector<double>& scores,
                                                 const ScoreAveragingPolicy& policy);

// The full policy forms the specification lists together: a course policy,
// term weighting and score averaging.
struct CompositeGradingPolicy {
    GradingPolicy coursePolicy;
    WeightedAcademicTerms terms;
    ScoreAveragingPolicy averaging;
};

// Canonical, deterministic, human-readable description. It is the policy's
// persistable identity: two equal policies produce equal strings, and it
// survives storage without needing a new database column per option.
[[nodiscard]] std::string describeGradingPolicy(const GradingPolicy& policy);
[[nodiscard]] std::string describePolicyIdentity(const CompositeGradingPolicy& policy);

} // namespace equilorien::academics
