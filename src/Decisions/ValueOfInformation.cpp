#include "Decisions/ValueOfInformation.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace equilorien::decisions {
namespace {

std::string numberText(double value)
{
    std::ostringstream stream;
    stream << std::setprecision(6) << std::defaultfloat << value;
    return stream.str();
}

std::string joinNumbers(const std::vector<double>& values)
{
    std::string text;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            text += ", ";
        }
        text += numberText(values[i]);
    }
    return text;
}

std::string joinStrings(const std::vector<std::string>& values)
{
    std::string text;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            text += ", ";
        }
        text += values[i];
    }
    return text;
}

bool informative(const EvaluationOutcome& outcome)
{
    return outcome.availability != core::Availability::Unknown
        && outcome.availability != core::Availability::NotApplicable
        && !outcome.recommendation.empty();
}

} // namespace

ValueOfInformationReport analyzeValueOfInformation(
    const EvaluationOutcome& baseline,
    const std::vector<UncertainInput>& inputs,
    const InputEvaluator& evaluator)
{
    ValueOfInformationReport report;
    report.baselineRecommendation = baseline.recommendation;

    for (const UncertainInput& input : inputs) {
        ValueOfInformationEntry entry;
        entry.inputId = input.id;
        entry.label = input.label.empty() ? input.id : input.label;
        entry.distinctRecommendations.push_back(baseline.recommendation);

        double maxSwing = 0.0;
        std::vector<std::string> otherRecommendations;

        if (evaluator) {
            for (double value : input.plausibleValues) {
                const EvaluationOutcome outcome = evaluator(input.id, value);
                if (!informative(outcome)) {
                    continue;
                }
                if (std::find(entry.distinctRecommendations.begin(), entry.distinctRecommendations.end(), outcome.recommendation)
                    == entry.distinctRecommendations.end()) {
                    entry.distinctRecommendations.push_back(outcome.recommendation);
                }
                if (outcome.recommendation != baseline.recommendation) {
                    entry.changingValues.push_back(value);
                    if (std::find(otherRecommendations.begin(), otherRecommendations.end(), outcome.recommendation)
                        == otherRecommendations.end()) {
                        otherRecommendations.push_back(outcome.recommendation);
                    }
                    maxSwing = std::max(maxSwing, std::fabs(outcome.value - baseline.value));
                }
            }
        }

        entry.changesRecommendation = !entry.changingValues.empty();
        entry.changingValueCount = entry.changingValues.size();
        entry.decisionImpact = entry.changesRecommendation ? maxSwing : 0.0;

        if (entry.changesRecommendation) {
            entry.prompt = "Clarify '" + entry.label + "': plausible value(s) "
                + joinNumbers(entry.changingValues) + " would change the recommendation from '"
                + baseline.recommendation + "' to " + joinStrings(otherRecommendations) + ".";
        } else {
            report.ignorableInputIds.push_back(input.id);
        }
        report.ranked.push_back(std::move(entry));
    }

    std::stable_sort(report.ranked.begin(), report.ranked.end(), [](const ValueOfInformationEntry& a, const ValueOfInformationEntry& b) {
        if (a.changesRecommendation != b.changesRecommendation) {
            return a.changesRecommendation;
        }
        if (a.decisionImpact != b.decisionImpact) {
            return a.decisionImpact > b.decisionImpact;
        }
        return a.changingValueCount > b.changingValueCount;
    });

    return report;
}

} // namespace equilorien::decisions
