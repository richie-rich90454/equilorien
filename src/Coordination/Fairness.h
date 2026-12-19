#pragma once

#include "Coordination/Ids.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::coordination {

// Fairness uses declared burden only: availability states the participants
// themselves submitted, plus the history the organizer recorded.
enum class FairnessObjective { MinMax, MinSum, MinInequality };
[[nodiscard]] const char* toString(FairnessObjective objective);

// One candidate schedule expressed as the burden it would add per participant.
struct FairnessOption {
    std::string id;
    std::string description;
    std::map<ParticipantId, double> burdenDelta;
};

struct FairnessEvaluation {
    std::string optionId;
    FairnessObjective objective{FairnessObjective::MinMax};
    double objectiveValue{0.0};
    double maximumBurden{0.0};
    double totalBurden{0.0};
    double inequality{0.0}; // population variance of resulting burdens
    std::map<ParticipantId, double> resultingBurden;
};

[[nodiscard]] double burdenFor(const std::map<ParticipantId, double>& history, const ParticipantId& id);

[[nodiscard]] FairnessEvaluation evaluateFairness(const FairnessOption& option,
                                                 const std::map<ParticipantId, double>& history,
                                                 FairnessObjective objective);

// Best first. Different objectives may rank the same options differently.
[[nodiscard]] std::vector<FairnessEvaluation> rankFairnessOptions(const std::vector<FairnessOption>& options,
                                                                 const std::map<ParticipantId, double>& history,
                                                                 FairnessObjective objective);

[[nodiscard]] std::optional<FairnessEvaluation> chooseFairnessOption(const std::vector<FairnessOption>& options,
                                                                     const std::map<ParticipantId, double>& history,
                                                                     FairnessObjective objective);

using BurdenLimits = std::map<ParticipantId, double>;

[[nodiscard]] bool withinBurdenLimits(const FairnessEvaluation& evaluation, const BurdenLimits& limits);

// Same choice, but skips schedules that exceed any participant's maximum
// accumulated burden.
[[nodiscard]] std::optional<FairnessEvaluation> chooseFairnessOption(const std::vector<FairnessOption>& options,
                                                                     const std::map<ParticipantId, double>& history,
                                                                     FairnessObjective objective,
                                                                     const BurdenLimits& limits);

[[nodiscard]] std::string explainFairnessChoice(const std::vector<FairnessEvaluation>& ranked,
                                                FairnessObjective objective);

} // namespace equilorien::coordination
