#include "Academics/Research.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace equilorien::academics {
namespace {

double clampProbability(double value)
{
    return std::clamp(value, 0.0, 1.0);
}

int ordinalRank(InformationValueLevel level)
{
    switch (level) {
    case InformationValueLevel::None: return 0;
    case InformationValueLevel::Low: return 1;
    case InformationValueLevel::Moderate: return 2;
    case InformationValueLevel::High: return 3;
    case InformationValueLevel::Decisive: return 4;
    }
    return 0;
}

} // namespace

const char* toString(InformationValueLevel level)
{
    switch (level) {
    case InformationValueLevel::None: return "none";
    case InformationValueLevel::Low: return "low";
    case InformationValueLevel::Moderate: return "moderate";
    case InformationValueLevel::High: return "high";
    case InformationValueLevel::Decisive: return "decisive";
    }
    return "unknown";
}

double binaryEntropy(double probability)
{
    const double p = clampProbability(probability);
    if (p <= 0.0 || p >= 1.0) {
        return 0.0;
    }
    return -p * std::log2(p) - (1.0 - p) * std::log2(1.0 - p);
}

std::optional<double> expectedInformationGain(const ResearchHypothesis& hypothesis)
{
    if (!hypothesis.probabilityIfSupported || !hypothesis.probabilityIfRefuted) {
        return std::nullopt;
    }
    const double likelihoodTrue = *hypothesis.probabilityIfSupported;
    const double likelihoodFalse = *hypothesis.probabilityIfRefuted;
    if (likelihoodTrue < 0.0 || likelihoodTrue > 1.0
        || likelihoodFalse < 0.0 || likelihoodFalse > 1.0) {
        return std::nullopt;
    }
    const double prior = clampProbability(hypothesis.priorProbability);
    const double priorEntropy = binaryEntropy(prior);
    if (priorEntropy <= 0.0) {
        return 0.0;
    }
    const double evidence = prior * likelihoodTrue + (1.0 - prior) * likelihoodFalse;
    double posteriorEntropy = 0.0;
    if (evidence > 0.0) {
        posteriorEntropy += evidence * binaryEntropy(
            clampProbability(prior * likelihoodTrue / evidence));
    }
    if (evidence < 1.0) {
        posteriorEntropy += (1.0 - evidence) * binaryEntropy(
            clampProbability(prior * (1.0 - likelihoodTrue) / (1.0 - evidence)));
    }
    return std::max(0.0, priorEntropy - posteriorEntropy);
}

ResearchAssessment assessResearchApproach(const ResearchApproach& approach,
                                          const std::vector<ResearchHypothesis>& hypotheses)
{
    ResearchAssessment assessment;
    assessment.approachId = approach.id;
    assessment.feasible = approach.feasible;
    assessment.ordinal = approach.ordinal;

    if (hypotheses.empty()) {
        assessment.rationale = approach.rationale.empty()
            ? "no hypothesis declared; ordinal assessment used instead of fabricated precision"
            : approach.rationale;
        return assessment;
    }

    double gain = 0.0;
    double priorEntropy = 0.0;
    for (const ResearchHypothesis& hypothesis : hypotheses) {
        const std::optional<double> partial = expectedInformationGain(hypothesis);
        if (!partial) {
            assessment.rationale = approach.rationale.empty()
                ? "no defensible outcome likelihoods; ordinal assessment used instead of fabricated precision"
                : approach.rationale;
            return assessment;
        }
        gain += *partial;
        priorEntropy += binaryEntropy(hypothesis.priorProbability);
    }

    assessment.quantified = true;
    assessment.informationGain = gain;
    assessment.uncertaintyReduction = priorEntropy > 0.0 ? std::clamp(gain / priorEntropy, 0.0, 1.0) : 0.0;
    if (!approach.expectedTime.isZero() && !approach.expectedTime.isNegative()) {
        assessment.valuePerHour = gain / (approach.expectedTime.minutes() / 60.0);
    }

    if (!approach.rationale.empty()) {
        assessment.rationale = approach.rationale;
    } else {
        assessment.rationale = "expected information gain " + std::to_string(gain) + " bits ("
            + std::to_string(assessment.uncertaintyReduction * 100.0) + "% of prior uncertainty)";
        if (gain > 0.0) {
            assessment.rationale += "; a refuted hypothesis still carries information";
        }
    }
    return assessment;
}

std::vector<ResearchAssessment> rankResearchApproaches(
    const std::vector<ResearchApproach>& approaches,
    const std::vector<ResearchHypothesis>& hypotheses)
{
    std::vector<ResearchAssessment> assessments;
    assessments.reserve(approaches.size());
    for (const ResearchApproach& approach : approaches) {
        assessments.push_back(assessResearchApproach(approach, hypotheses));
    }
    std::stable_sort(assessments.begin(), assessments.end(),
        [](const ResearchAssessment& a, const ResearchAssessment& b) {
            if (a.feasible != b.feasible) {
                return a.feasible;
            }
            if (ordinalRank(a.ordinal) != ordinalRank(b.ordinal)) {
                return ordinalRank(a.ordinal) > ordinalRank(b.ordinal);
            }
            const double aGain = a.informationGain.value_or(-1.0);
            const double bGain = b.informationGain.value_or(-1.0);
            if (aGain != bGain) {
                return aGain > bGain;
            }
            const double aRate = a.valuePerHour.value_or(-1.0);
            const double bRate = b.valuePerHour.value_or(-1.0);
            if (aRate != bRate) {
                return aRate > bRate;
            }
            return a.approachId < b.approachId;
        });
    return assessments;
}

} // namespace equilorien::academics
