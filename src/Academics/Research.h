#pragma once

#include "Core/Result.h"
#include "Core/Time.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

// An ordinal reading of information value. It is used when a numerical
// information gain would be fabricated precision.
enum class InformationValueLevel { None, Low, Moderate, High, Decisive };

[[nodiscard]] const char* toString(InformationValueLevel level);

// A hypothesis with the probabilities the approach is assumed to distinguish.
// probabilityIfSupported is P(evidence | hypothesis true) and
// probabilityIfRefuted is P(evidence | hypothesis false).
struct ResearchHypothesis {
    std::string id;
    double priorProbability{0.5};
    std::optional<double> probabilityIfSupported;
    std::optional<double> probabilityIfRefuted;
};

struct ResearchApproach {
    std::string id;
    std::string name;
    core::Duration expectedTime;
    // Normalised resource cost (money, compute, supervision); 0 is free.
    double costScore{0.0};
    bool feasible{true};
    std::vector<std::string> requiredResources;
    std::optional<core::Duration> timeToMeaningfulResult;
    // Declared when no honest quantification is possible.
    InformationValueLevel ordinal{InformationValueLevel::Moderate};
    std::string rationale;
};

struct ResearchAssessment {
    std::string approachId;
    // Bits of mutual information, only when the likelihoods make it defensible.
    std::optional<double> informationGain;
    // Fraction of the prior entropy the approach is expected to remove, 0..1.
    double uncertaintyReduction{0.0};
    InformationValueLevel ordinal{InformationValueLevel::Moderate};
    bool quantified{false};
    bool feasible{true};
    // Information gain per hour, when quantified and the duration is positive.
    std::optional<double> valuePerHour;
    std::string rationale;
};

// Shannon entropy in bits of a Bernoulli probability.
[[nodiscard]] double binaryEntropy(double probability);

// Expected mutual information between the experiment outcome and the
// hypothesis, in bits. Returns nullopt when the likelihoods are absent or not
// in [0, 1], rather than inventing a number.
[[nodiscard]] std::optional<double> expectedInformationGain(const ResearchHypothesis& hypothesis);

// Evaluates one approach. The result is quantified only when every relevant
// hypothesis has defensible likelihoods; otherwise the declared ordinal and an
// explicit rationale are returned.
[[nodiscard]] ResearchAssessment assessResearchApproach(const ResearchApproach& approach,
                                                        const std::vector<ResearchHypothesis>& hypotheses);

// Feasible approaches first, then higher ordinal, then higher information gain
// per hour, then shorter time. Deterministic.
[[nodiscard]] std::vector<ResearchAssessment> rankResearchApproaches(
    const std::vector<ResearchApproach>& approaches,
    const std::vector<ResearchHypothesis>& hypotheses);

} // namespace equilorien::academics
