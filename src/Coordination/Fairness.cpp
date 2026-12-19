#include "Coordination/Fairness.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace equilorien::coordination {

const char* toString(FairnessObjective objective)
{
    switch (objective) {
    case FairnessObjective::MinMax: return "min-max accumulated burden";
    case FairnessObjective::MinSum: return "min total burden";
    case FairnessObjective::MinInequality: return "min inequality";
    }
    return "min-max accumulated burden";
}

double burdenFor(const std::map<ParticipantId, double>& history, const ParticipantId& id)
{
    const auto it = history.find(id);
    return it == history.end() ? 0.0 : it->second;
}

FairnessEvaluation evaluateFairness(const FairnessOption& option, const std::map<ParticipantId, double>& history,
                                    FairnessObjective objective)
{
    FairnessEvaluation evaluation;
    evaluation.optionId = option.id;
    evaluation.objective = objective;

    std::set<ParticipantId> everyone;
    for (const auto& [participant, burden] : history) {
        everyone.insert(participant);
        evaluation.resultingBurden[participant] = burden;
    }
    for (const auto& [participant, delta] : option.burdenDelta) {
        everyone.insert(participant);
        evaluation.resultingBurden[participant] += delta;
    }
    for (const auto& participant : everyone) {
        if (evaluation.resultingBurden.find(participant) == evaluation.resultingBurden.end()) {
            evaluation.resultingBurden[participant] = 0.0;
        }
    }

    double maximum = 0.0;
    double total = 0.0;
    for (const auto& [participant, burden] : evaluation.resultingBurden) {
        (void)participant;
        maximum = std::max(maximum, burden);
        total += burden;
    }
    const double count = static_cast<double>(evaluation.resultingBurden.size());
    const double mean = count > 0.0 ? total / count : 0.0;
    double variance = 0.0;
    for (const auto& [participant, burden] : evaluation.resultingBurden) {
        (void)participant;
        variance += (burden - mean) * (burden - mean);
    }
    variance = count > 0.0 ? variance / count : 0.0;

    evaluation.maximumBurden = maximum;
    evaluation.totalBurden = total;
    evaluation.inequality = variance;

    switch (objective) {
    case FairnessObjective::MinMax: evaluation.objectiveValue = maximum; break;
    case FairnessObjective::MinSum: evaluation.objectiveValue = total; break;
    case FairnessObjective::MinInequality: evaluation.objectiveValue = variance; break;
    }
    return evaluation;
}

std::vector<FairnessEvaluation> rankFairnessOptions(const std::vector<FairnessOption>& options,
                                                    const std::map<ParticipantId, double>& history,
                                                    FairnessObjective objective)
{
    std::vector<FairnessEvaluation> ranked;
    ranked.reserve(options.size());
    for (const auto& option : options) {
        ranked.push_back(evaluateFairness(option, history, objective));
    }
    std::sort(ranked.begin(), ranked.end(), [](const FairnessEvaluation& left, const FairnessEvaluation& right) {
        if (left.objectiveValue != right.objectiveValue) {
            return left.objectiveValue < right.objectiveValue;
        }
        return left.optionId < right.optionId;
    });
    return ranked;
}

std::optional<FairnessEvaluation> chooseFairnessOption(const std::vector<FairnessOption>& options,
                                                       const std::map<ParticipantId, double>& history,
                                                       FairnessObjective objective)
{
    const auto ranked = rankFairnessOptions(options, history, objective);
    if (ranked.empty()) {
        return std::nullopt;
    }
    return ranked.front();
}

bool withinBurdenLimits(const FairnessEvaluation& evaluation, const BurdenLimits& limits)
{
    for (const auto& [participant, maximum] : limits) {
        const auto it = evaluation.resultingBurden.find(participant);
        const double burden = it == evaluation.resultingBurden.end() ? 0.0 : it->second;
        if (burden > maximum) {
            return false;
        }
    }
    return true;
}

std::optional<FairnessEvaluation> chooseFairnessOption(const std::vector<FairnessOption>& options,
                                                       const std::map<ParticipantId, double>& history,
                                                       FairnessObjective objective, const BurdenLimits& limits)
{
    const auto ranked = rankFairnessOptions(options, history, objective);
    for (const auto& evaluation : ranked) {
        if (withinBurdenLimits(evaluation, limits)) {
            return evaluation;
        }
    }
    return std::nullopt;
}

std::string explainFairnessChoice(const std::vector<FairnessEvaluation>& ranked, FairnessObjective objective)
{
    if (ranked.empty()) {
        return "No candidate schedule was available for the " + std::string(toString(objective))
               + " objective.";
    }
    const FairnessEvaluation& best = ranked.front();
    std::ostringstream stream;
    stream.setf(std::ios::fixed);
    stream.precision(2);
    stream << "Chose '" << best.optionId << "' for " << toString(objective) << ": objective "
           << best.objectiveValue << ", highest burden " << best.maximumBurden << ", total " << best.totalBurden
           << ", inequality " << best.inequality << ".";
    if (ranked.size() > 1) {
        stream << " Next best '" << ranked[1].optionId << "' has objective " << ranked[1].objectiveValue
               << " (highest " << ranked[1].maximumBurden << ", total " << ranked[1].totalBurden << ").";
    }
    return stream.str();
}

} // namespace equilorien::coordination
