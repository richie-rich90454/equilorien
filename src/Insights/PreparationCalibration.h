#pragma once

#include "Insights/Observations.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::insights {

// A model the user has explicitly configured. It *assumes* that score
// improvement is proportional to prepared time. Without such a configuration
// the analysis reports descriptive statistics only.
struct PreparationEfficiencyModelConfig {
    std::string modelId;
    bool assumesLinearEfficiency{true};
};

struct PreparationAnalysisConfig {
    std::size_t minimumSampleSize{5};
    // Absent by default: no efficiency parameter is estimated unless the user
    // has configured a model that assumes one.
    std::optional<PreparationEfficiencyModelConfig> configuredModel;
};

// A parameter estimated *under a stated assumption*, never a causal effect.
struct AssumedEfficiencyEstimate {
    std::string modelId;
    double scoreFractionPerPreparedHour{0.0};
    std::string label;
};

struct PreparationAnalysis {
    std::size_t sampleSize{0};
    std::size_t excludedInvalidCount{0};
    bool hasDescriptiveStatistics{false};
    std::string reason;

    double meanPreparedMinutes{0.0};
    double standardDeviationPreparedMinutes{0.0};
    double meanScoreFraction{0.0};
    double standardDeviationScoreFraction{0.0};

    // Pearson correlation between prepared minutes and score fraction. It is
    // an association, not an effect.
    std::optional<double> correlationPreparationScore;

    // Always present: descriptive results never imply causation.
    std::string caution;

    // Present only when the user configured an efficiency model and the
    // sample was sufficient. The label states that it is an assumption.
    std::optional<AssumedEfficiencyEstimate> assumedEfficiency;
};

// Descriptive preparation analysis. A higher score after longer preparation
// does not prove that preparation caused the score.
[[nodiscard]] PreparationAnalysis analyzePreparation(
    const std::vector<PreparationObservation>& observations,
    const PreparationAnalysisConfig& config = {});

} // namespace equilorien::insights
