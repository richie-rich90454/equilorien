#include "Decisions/Consequences.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace equilorien::decisions {
namespace {

int ordinalLevel(core::Ordinal ordinal)
{
    switch (ordinal) {
    case core::Ordinal::VeryLow: return 1;
    case core::Ordinal::Low: return 2;
    case core::Ordinal::Medium: return 3;
    case core::Ordinal::High: return 4;
    case core::Ordinal::VeryHigh: return 5;
    case core::Ordinal::Critical: return 6;
    }
    return 0;
}

std::string minutesText(const core::Duration& duration)
{
    return std::to_string(duration.minutes()) + " min";
}

} // namespace

const char* toString(ConsequenceKind kind) noexcept
{
    switch (kind) {
    case ConsequenceKind::BinaryEligibilityLoss: return "binary eligibility loss";
    case ConsequenceKind::FixedLatePenalty: return "fixed late penalty";
    case ConsequenceKind::IncreasingLatePenalty: return "increasing late penalty";
    case ConsequenceKind::StepwisePenalty: return "stepwise penalty";
    case ConsequenceKind::ReducedRecoveryOptions: return "reduced recovery options";
    case ConsequenceKind::DelayedDependents: return "delayed dependents";
    case ConsequenceKind::ParticipantInconvenience: return "participant inconvenience";
    }
    return "unknown consequence";
}

ConsequenceEvaluation evaluateDeadlineConsequence(
    const DeadlineConsequenceModel& model,
    std::optional<core::Instant> completion)
{
    ConsequenceEvaluation evaluation;
    evaluation.kind = model.kind;
    evaluation.unit = model.unit;

    if (!completion) {
        evaluation.availability = core::Availability::Unknown;
        evaluation.explanation = "completion instant unknown; the consequence is not evaluated and is not zero";
        return evaluation;
    }

    evaluation.availability = core::Availability::Known;

    const auto rawLateness = *completion - model.deadline;
    if (rawLateness <= rawLateness.zero()) {
        evaluation.lateness = core::Duration::zero();
        evaluation.magnitude = 0.0;
        evaluation.explanation = "completed at or before the deadline";
        if (model.kind == ConsequenceKind::BinaryEligibilityLoss) {
            evaluation.unit = "eligibility";
        } else if (model.kind == ConsequenceKind::ReducedRecoveryOptions) {
            evaluation.unit = "recovery options";
        } else if (model.kind == ConsequenceKind::DelayedDependents) {
            evaluation.unit = "minutes";
        } else if (model.kind == ConsequenceKind::ParticipantInconvenience) {
            evaluation.unit = "ordinal-level";
        }
        return evaluation;
    }

    const core::Duration lateness = core::Duration::fromSeconds(rawLateness.count());
    evaluation.lateness = lateness;
    const double hours = lateness.minutes() / 60.0;

    switch (model.kind) {
    case ConsequenceKind::BinaryEligibilityLoss:
        evaluation.magnitude = 1.0;
        evaluation.unit = "eligibility";
        evaluation.eligibilityLost = true;
        evaluation.explanation = "completed " + minutesText(lateness) + " late: eligibility is lost";
        break;

    case ConsequenceKind::FixedLatePenalty:
        evaluation.magnitude = model.fixedPenalty;
        evaluation.explanation = "completed " + minutesText(lateness) + " late: fixed penalty applies";
        break;

    case ConsequenceKind::IncreasingLatePenalty: {
        const double growth = std::exp(model.compoundingRate * hours);
        evaluation.magnitude = model.fixedPenalty + model.perHourPenalty * hours * growth;
        evaluation.explanation = "completed " + minutesText(lateness) + " late: linear penalty "
            + std::to_string(model.perHourPenalty) + "/hour"
            + (model.compoundingRate != 0.0 ? " with compounding" : "");
        break;
    }

    case ConsequenceKind::StepwisePenalty: {
        double stepPenalty = 0.0;
        std::optional<core::Duration> reached;
        for (const PenaltyStep& step : model.steps) {
            if (step.afterLateness <= lateness) {
                stepPenalty = step.penalty;
                reached = step.afterLateness;
            }
        }
        evaluation.magnitude = model.fixedPenalty + stepPenalty;
        evaluation.explanation = "completed " + minutesText(lateness) + " late: "
            + (reached ? "step at " + minutesText(*reached) : std::string("no step reached"))
            + " applies";
        break;
    }

    case ConsequenceKind::ReducedRecoveryOptions:
        evaluation.magnitude = static_cast<double>(model.recoveryOptionsLost);
        evaluation.unit = "recovery options";
        evaluation.explanation = "completed " + minutesText(lateness) + " late: "
            + std::to_string(model.recoveryOptionsLost) + " recovery option(s) lost";
        break;

    case ConsequenceKind::DelayedDependents: {
        core::Duration total;
        for (const core::Duration& delay : model.dependentDelays) {
            total += delay;
        }
        evaluation.magnitude = total.minutes();
        evaluation.unit = "minutes";
        evaluation.explanation = "completed " + minutesText(lateness) + " late: "
            + std::to_string(model.dependentDelays.size()) + " dependent(s) delayed by "
            + minutesText(total);
        break;
    }

    case ConsequenceKind::ParticipantInconvenience:
        evaluation.magnitude = static_cast<double>(ordinalLevel(model.inconvenience));
        evaluation.unit = "ordinal-level";
        evaluation.explanation = "completed " + minutesText(lateness) + " late: participant inconvenience level "
            + std::to_string(ordinalLevel(model.inconvenience));
        break;
    }

    return evaluation;
}

} // namespace equilorien::decisions
