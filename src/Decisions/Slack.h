#pragma once

#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// Time slack is a balance, not a score:
//
//     slack = feasibleCapacity - remainingEffort
//
// Feasible capacity is counted only in supplied windows, after removing
// commitments, protected time and dependency-blocked time, restricted to
// [earliestStart, deadline], and only fragments at least as long as the
// minimum session length.
struct SlackInput {
    std::vector<core::Interval> availableWindows;
    std::vector<core::Interval> commitments;
    std::vector<core::Interval> protectedTime;
    std::vector<core::Interval> dependencyWindows;
    std::optional<core::Instant> earliestStart;
    std::optional<core::Instant> deadline;
    core::Metric<core::Duration> remainingEffort;
    core::Duration minimumSessionLength;
};

struct SlackResult {
    core::Availability availability{core::Availability::Unknown};
    core::Duration feasibleCapacity;
    core::Duration remainingEffort;
    core::Duration slack;
    // True only when the slack is known and non-negative.
    bool feasible{false};
    // Reported explicitly; a negative balance is never clamped to zero.
    bool hasNegativeSlack{false};
    std::vector<core::Interval> usableWindows;
    std::string basis;
};

// When remaining effort is unknown the result keeps Availability::Unknown and
// a zero numeric balance; that zero is not an estimate of the slack.
[[nodiscard]] SlackResult computeSlack(const SlackInput& input);

} // namespace equilorien::decisions
