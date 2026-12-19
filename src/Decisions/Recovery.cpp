#include "Decisions/Recovery.h"

#include <algorithm>
#include <string>
#include <vector>

namespace equilorien::decisions {
namespace {

bool usable(core::Availability availability)
{
    return availability != core::Availability::Unknown
        && availability != core::Availability::NotApplicable;
}

int availabilityRank(core::Availability availability)
{
    switch (availability) {
    case core::Availability::Known: return 0;
    case core::Availability::Derived: return 1;
    case core::Availability::Estimated: return 2;
    case core::Availability::Defaulted: return 3;
    case core::Availability::Unknown: return 4;
    case core::Availability::NotApplicable: return 5;
    }
    return 5;
}

core::Availability combine(core::Availability a, core::Availability b)
{
    return availabilityRank(a) >= availabilityRank(b) ? a : b;
}

const char* policyName(AttemptPolicy policy)
{
    switch (policy) {
    case AttemptPolicy::BestOf: return "best-of";
    case AttemptPolicy::Average: return "average";
    case AttemptPolicy::Replacement: return "replacement";
    case AttemptPolicy::Cap: return "cap";
    }
    return "unknown";
}

} // namespace

std::optional<double> applyAttemptPolicy(
    AttemptPolicy policy,
    const std::vector<AttemptOutcome>& attempts,
    std::optional<double> cap)
{
    if (policy == AttemptPolicy::Replacement) {
        // The later attempt replaces the earlier one. An unknown final attempt
        // yields no value rather than silently falling back.
        if (attempts.empty() || !usable(attempts.back().availability)) {
            return std::nullopt;
        }
        return attempts.back().value;
    }

    std::vector<double> known;
    for (const AttemptOutcome& attempt : attempts) {
        if (usable(attempt.availability)) {
            known.push_back(attempt.value);
        }
    }
    if (known.empty()) {
        return std::nullopt;
    }

    switch (policy) {
    case AttemptPolicy::Average: {
        double sum = 0.0;
        for (double value : known) {
            sum += value;
        }
        return sum / static_cast<double>(known.size());
    }
    case AttemptPolicy::Cap: {
        const double best = *std::max_element(known.begin(), known.end());
        return cap ? std::min(best, *cap) : best;
    }
    case AttemptPolicy::BestOf:
    case AttemptPolicy::Replacement:
        break;
    }
    return *std::max_element(known.begin(), known.end());
}

RecoveryAssessment evaluateRecovery(const RecoveryComparison& comparison)
{
    RecoveryAssessment result;
    result.optionId = comparison.recovery.id;
    result.requiresApproval = comparison.recovery.requiresApproval;
    result.futureEffort = comparison.recovery.requiredEffort;

    bool feasible = true;
    std::string feasibilityNote = "recovery window is feasible";
    if (comparison.recovery.remainingAttempts == 0) {
        feasible = false;
        feasibilityNote = "no recovery attempts remain";
    }
    if (comparison.recovery.earliest && comparison.recovery.latest
        && *comparison.recovery.earliest > *comparison.recovery.latest) {
        feasible = false;
        feasibilityNote = "recovery earliest instant is after its latest instant";
    }
    const core::Interval& horizon = comparison.context.horizon;
    if (!horizon.isUnbounded() && !horizon.isEmpty()) {
        if (comparison.recovery.earliest && *comparison.recovery.earliest >= horizon.end()) {
            feasible = false;
            feasibilityNote = "recovery starts after the planning horizon";
        } else if (comparison.recovery.latest && *comparison.recovery.latest < horizon.begin()) {
            feasible = false;
            feasibilityNote = "recovery window ends before the planning horizon";
        }
    }
    result.feasible = feasible;

    if (usable(comparison.prepareNow.availability)) {
        result.prepareNowValue = comparison.prepareNow.expectedValue;
    }
    if (usable(comparison.limitedPreparation.availability)) {
        result.limitedNowValue = comparison.limitedPreparation.expectedValue;
    }

    const std::optional<double> cap = comparison.scoreCap
        ? comparison.scoreCap
        : comparison.recovery.scoreCap;

    std::vector<AttemptOutcome> attempts;
    if (comparison.limitedPreparation.availability != core::Availability::NotApplicable) {
        AttemptOutcome limited;
        limited.availability = result.limitedNowValue
            ? comparison.limitedPreparation.availability
            : core::Availability::Unknown;
        if (result.limitedNowValue) {
            limited.value = *result.limitedNowValue;
        }
        attempts.push_back(limited);
    }

    AttemptOutcome recoveryAttempt;
    recoveryAttempt.availability = core::Availability::Unknown;
    if (comparison.recovery.expectedScore) {
        recoveryAttempt.value = *comparison.recovery.expectedScore;
        recoveryAttempt.availability = comparison.recovery.availability == core::Availability::Unknown
            ? core::Availability::Estimated
            : comparison.recovery.availability;
    }
    if (recoveryAttempt.availability != core::Availability::NotApplicable) {
        attempts.push_back(recoveryAttempt);
    }

    core::Availability outcomeAvailability = core::Availability::Unknown;
    std::optional<double> recovered;
    std::string outcomeBasis;

    const bool anyUnresolved = std::any_of(attempts.begin(), attempts.end(), [](const AttemptOutcome& attempt) {
        return attempt.availability == core::Availability::Unknown;
    });

    if (anyUnresolved) {
        // An unknown attempt could be better or worse; aggregating only the
        // known ones would overstate the recovered outcome.
        outcomeBasis = "at least one declared attempt has an unknown outcome; recovery value is not fabricated";
    } else if (attempts.empty()) {
        outcomeBasis = "no attempt outcome is declared";
    } else {
        recovered = applyAttemptPolicy(comparison.policy, attempts, cap);
        if (recovered) {
            outcomeAvailability = core::Availability::Known;
            for (const AttemptOutcome& attempt : attempts) {
                outcomeAvailability = combine(outcomeAvailability, attempt.availability);
            }
            outcomeBasis = std::string(policyName(comparison.policy)) + " over "
                + std::to_string(attempts.size()) + " attempt outcome(s)";
        } else {
            outcomeBasis = "the attempt policy produced no value";
        }
    }

    result.recoveredOutcome = recovered;

    if (recovered && feasible) {
        const double effortCost =
            comparison.effortCostPerHour * (comparison.recovery.requiredEffort.minutes() / 60.0);
        const double net = *recovered - effortCost - comparison.opportunityCost - comparison.uncertaintyPenalty;
        result.recoveryNetValue = net;
        result.availability = outcomeAvailability;
        if (result.prepareNowValue) {
            result.advantageOverPrepareNow = net - *result.prepareNowValue;
        }
        result.basis = outcomeBasis + "; net = recovered - effortCost(" + std::to_string(effortCost)
            + ") - opportunityCost(" + std::to_string(comparison.opportunityCost)
            + ") - uncertaintyPenalty(" + std::to_string(comparison.uncertaintyPenalty) + ")";
        if (comparison.recovery.requiresApproval) {
            result.basis += "; requires approval before the attempt";
        }
    } else {
        result.availability = feasible ? outcomeAvailability : core::Availability::Unknown;
        result.basis = feasibilityNote + "; " + outcomeBasis;
    }

    return result;
}

} // namespace equilorien::decisions
