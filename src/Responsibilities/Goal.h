#pragma once

#include "Core/Time.h"
#include "Core/Types.h"
#include "Responsibilities/Responsibility.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::responsibilities {

using GoalId = core::StrongId<struct GoalTag>;

// A desired longer-term result. It is deliberately not a Responsibility: it
// has no lifecycle, no deadline semantics of its own and no work session.
// Many responsibilities may contribute to one goal, and a goal may be
// achieved by different combinations of them.
struct Goal {
    GoalId id;
    std::string title;
    std::string description;
    std::string domainId;

    // Optional anchor: the project or responsibility that owns the goal.
    std::optional<ResponsibilityId> anchor;

    core::Metric<core::Ordinal> importance;
    std::optional<core::Instant> targetDate;

    // A goal is a measurable result, not a checkbox. currentValue is compared
    // with targetValue in the goal's own unit.
    double targetValue{1.0};
    double currentValue{0.0};
    std::string unit;

    std::vector<ResponsibilityId> contributingResponsibilities;

    // Progress is clamped to 0..1; a target of zero or less is already met.
    [[nodiscard]] double progressFraction() const;
    [[nodiscard]] bool achieved() const;
};

// Aggregates the progress of the contributing responsibilities into a goal's
// current value. Each contribution is worth its progress fraction times its
// share, so one stalled responsibility is visible instead of averaged away.
[[nodiscard]] double aggregatedProgress(const Goal& goal,
                                        const std::vector<std::pair<ResponsibilityId, double>>& contributions);

} // namespace equilorien::responsibilities
