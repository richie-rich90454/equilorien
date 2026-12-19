#pragma once

#include "Core/Types.h"

#include <functional>
#include <string>
#include <vector>

namespace equilorien::decisions {

struct EvaluationOutcome {
    std::string recommendation;
    double value{0.0};
    core::Availability availability{core::Availability::Known};
};

struct UncertainInput {
    std::string id;
    std::string label;
    // Discrete plausible values supplied by the caller. An interval with no
    // probability model is expanded into values by the caller, not here.
    std::vector<double> plausibleValues;
};

// Re-runs the evaluation for a concrete value of one uncertain input.
using InputEvaluator = std::function<EvaluationOutcome(const std::string& inputId, double value)>;

struct ValueOfInformationEntry {
    std::string inputId;
    std::string label;
    bool changesRecommendation{false};
    std::size_t changingValueCount{0};
    double decisionImpact{0.0};
    std::vector<double> changingValues;
    std::vector<std::string> distinctRecommendations;
    // Empty when the input does not matter; such inputs are never asked about.
    std::string prompt;
};

struct ValueOfInformationReport {
    std::string baselineRecommendation;
    std::vector<ValueOfInformationEntry> ranked; // impactful entries first
    std::vector<std::string> ignorableInputIds;
};

// Measures decision impact by whether the recommendation changes, not by how
// uncertain the input looks.
[[nodiscard]] ValueOfInformationReport analyzeValueOfInformation(
    const EvaluationOutcome& baseline,
    const std::vector<UncertainInput>& inputs,
    const InputEvaluator& evaluator);

} // namespace equilorien::decisions
