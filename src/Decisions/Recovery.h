#pragma once

#include "Decisions/Models.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// How repeated attempts combine. BestOf keeps the best attempt, Average takes
// the mean, Replacement lets the later attempt replace the earlier one, and Cap
// bounds the best attempt by a declared cap.
enum class AttemptPolicy { BestOf, Average, Replacement, Cap };

struct AttemptOutcome {
    double value{0.0};
    core::Availability availability{core::Availability::Unknown};
};

// Applies the policy to the attempts that are actually available. Returns
// nullopt when no attempt has a known value. A cap is a bound, not an extra
// attempt: it can lower an outcome but never adds improvement.
[[nodiscard]] std::optional<double> applyAttemptPolicy(
    AttemptPolicy policy,
    const std::vector<AttemptOutcome>& attempts,
    std::optional<double> cap = std::nullopt);

// Compares "prepare now" against "limited preparation now + contingent
// recovery later".
//
// No double counting: the recovered outcome is the attempt policy applied to
// the limited and recovery attempts. It is never limited + full recovery, and
// importance is not part of this interface at all, so no retake multiplier can
// be applied to it. The recovered outcome is reported only when every declared
// attempt has a resolved outcome; an unknown attempt is not silently dropped.
struct RecoveryComparison {
    OutcomeEstimate prepareNow;
    OutcomeEstimate limitedPreparation;
    RecoveryOption recovery;
    AttemptPolicy policy {AttemptPolicy::BestOf};
    // Explicit cap for AttemptPolicy::Cap. Falls back to recovery.scoreCap.
    std::optional<double> scoreCap;
    // Costs expressed in the same outcome unit. Effort cost is only charged
    // when a per-hour value is declared; the required effort is always
    // reported.
    double effortCostPerHour {0.0};
    double opportunityCost {0.0};
    double uncertaintyPenalty {0.0};
    EvaluationContext context;
};

struct RecoveryAssessment {
    std::string optionId;
    core::Availability availability{core::Availability::Unknown};
    bool feasible{false};
    bool requiresApproval{false};
    std::optional<double> prepareNowValue;
    std::optional<double> limitedNowValue;
    std::optional<double> recoveredOutcome;
    std::optional<double> recoveryNetValue;
    std::optional<double> advantageOverPrepareNow;
    core::Duration futureEffort;
    std::string basis;
};

[[nodiscard]] RecoveryAssessment evaluateRecovery(const RecoveryComparison& comparison);

} // namespace equilorien::decisions
