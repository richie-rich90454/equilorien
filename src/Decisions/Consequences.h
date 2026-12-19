#pragma once

#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// Consequences of missing a deadline are modelled as explicit kinds. They are
// not collapsed into a single urgency number: losing eligibility, paying a
// penalty, losing recovery options and delaying dependents are different
// events with different units.
enum class ConsequenceKind {
    BinaryEligibilityLoss,
    FixedLatePenalty,
    IncreasingLatePenalty,
    StepwisePenalty,
    ReducedRecoveryOptions,
    DelayedDependents,
    ParticipantInconvenience
};

struct PenaltyStep {
    core::Duration afterLateness; // applies once lateness reaches this value
    double penalty{0.0};
};

struct DeadlineConsequenceModel {
    ConsequenceKind kind{ConsequenceKind::FixedLatePenalty};
    core::Instant deadline{};

    double fixedPenalty{0.0};
    double perHourPenalty{0.0};
    // Multiplies the linear term by exp(compoundingRate * hours). Zero means a
    // purely linear penalty.
    double compoundingRate{0.0};
    std::vector<PenaltyStep> steps;

    int recoveryOptionsLost{0};
    std::vector<core::Duration> dependentDelays;

    core::Ordinal inconvenience{core::Ordinal::Low};

    std::string unit{"penalty points"};
    std::string description;
};

struct ConsequenceEvaluation {
    ConsequenceKind kind{ConsequenceKind::FixedLatePenalty};
    core::Availability availability{core::Availability::Unknown};
    double magnitude{0.0};
    std::string unit;
    bool eligibilityLost{false};
    std::optional<core::Duration> lateness;
    std::string explanation;
};

// Evaluates the declared model at a completion instant. A missing completion
// instant yields Availability::Unknown (never a zero consequence). Completion
// at or before the deadline yields no late consequence.
[[nodiscard]] ConsequenceEvaluation evaluateDeadlineConsequence(
    const DeadlineConsequenceModel& model,
    std::optional<core::Instant> completion);

[[nodiscard]] const char* toString(ConsequenceKind kind) noexcept;

} // namespace equilorien::decisions
