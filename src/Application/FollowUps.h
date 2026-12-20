#pragma once

#include "Core/Time.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace equilorien::application {

// A follow-up is an obligation that outlives a single reminder: it keeps an
// explicit state until the user acknowledges, dismisses, completes or
// reschedules it.
enum class FollowUpState {
    Pending,
    Acknowledged,
    Dismissed,
    Completed
};

[[nodiscard]] const char* toString(FollowUpState state);
[[nodiscard]] std::optional<FollowUpState> followUpStateFrom(std::string_view text);

// Empty means one-off. Anything else must be a supported recurrence.
[[nodiscard]] bool isSupportedRecurrence(std::string_view recurrence);

// The next occurrence after `dueAt`. Returns nullopt for a one-off follow-up, an
// unsupported recurrence or a non-positive interval. Monthly recurrence keeps
// the day of month and clamps it to the last day of a shorter month.
[[nodiscard]] std::optional<core::Instant> nextFollowUpOccurrence(core::Instant dueAt,
                                                                 std::string_view recurrence,
                                                                 int interval);

// Whether a state change is meaningful. The same state is always allowed
// (rescheduling keeps the state); completed is terminal.
[[nodiscard]] bool canTransition(FollowUpState from, FollowUpState to);

struct FollowUpItem {
    std::string id;
    std::string responsibilityId;
    core::Instant dueAt{};
    FollowUpState state{FollowUpState::Pending};
    std::string recurrence;
    int recurrenceInterval{1};
};

// Open follow-ups whose due time has passed, oldest first. A dismissed or
// completed follow-up is never delivered again.
[[nodiscard]] std::vector<FollowUpItem> dueFollowUps(const std::vector<FollowUpItem>& followUps,
                                                     core::Instant now);

} // namespace equilorien::application
