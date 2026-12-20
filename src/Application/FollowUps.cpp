#include "Application/FollowUps.h"

#include <algorithm>
#include <chrono>

namespace equilorien::application {

const char* toString(FollowUpState state)
{
    switch (state) {
    case FollowUpState::Pending: return "pending";
    case FollowUpState::Acknowledged: return "acknowledged";
    case FollowUpState::Dismissed: return "dismissed";
    case FollowUpState::Completed: return "completed";
    }
    return "pending";
}

std::optional<FollowUpState> followUpStateFrom(std::string_view text)
{
    if (text == "pending") {
        return FollowUpState::Pending;
    }
    if (text == "acknowledged") {
        return FollowUpState::Acknowledged;
    }
    if (text == "dismissed") {
        return FollowUpState::Dismissed;
    }
    if (text == "completed") {
        return FollowUpState::Completed;
    }
    return std::nullopt;
}

bool isSupportedRecurrence(std::string_view recurrence)
{
    return recurrence.empty() || recurrence == "daily" || recurrence == "weekly" || recurrence == "monthly";
}

std::optional<core::Instant> nextFollowUpOccurrence(core::Instant dueAt, std::string_view recurrence,
                                                    int interval)
{
    if (interval <= 0 || !isSupportedRecurrence(recurrence) || recurrence.empty()) {
        return std::nullopt;
    }
    if (recurrence == "daily") {
        return dueAt + std::chrono::days(interval);
    }
    if (recurrence == "weekly") {
        return dueAt + std::chrono::days(7 * interval);
    }

    // Monthly: keep the wall time, move the calendar month and clamp the day.
    const std::chrono::sys_seconds point(dueAt.time_since_epoch());
    const auto dayPoint = std::chrono::floor<std::chrono::days>(point);
    const std::chrono::year_month_day ymd{dayPoint};
    const auto timeOfDay = point - dayPoint;
    const std::chrono::year_month_day firstOfTarget =
        std::chrono::year_month_day{ymd.year(), ymd.month(), std::chrono::day{1}}
        + std::chrono::months{interval};
    const unsigned lastDay = static_cast<unsigned>(
        (firstOfTarget.year() / firstOfTarget.month() / std::chrono::last).day());
    const unsigned day = std::min<unsigned>(static_cast<unsigned>(ymd.day()), lastDay);
    const std::chrono::year_month_day target{firstOfTarget.year(), firstOfTarget.month(),
                                             std::chrono::day{day}};
    const std::chrono::sys_days targetDays{target};
    return core::Instant((std::chrono::sys_seconds(targetDays.time_since_epoch()) + timeOfDay).time_since_epoch());
}

bool canTransition(FollowUpState from, FollowUpState to)
{
    if (from == to) {
        return true;
    }
    switch (from) {
    case FollowUpState::Pending:
        return to == FollowUpState::Acknowledged || to == FollowUpState::Dismissed
            || to == FollowUpState::Completed;
    case FollowUpState::Acknowledged:
        return to == FollowUpState::Dismissed || to == FollowUpState::Completed
            || to == FollowUpState::Pending;
    case FollowUpState::Dismissed:
        return to == FollowUpState::Pending;
    case FollowUpState::Completed:
        return false;
    }
    return false;
}

std::vector<FollowUpItem> dueFollowUps(const std::vector<FollowUpItem>& followUps, core::Instant now)
{
    std::vector<FollowUpItem> due;
    for (const FollowUpItem& item : followUps) {
        if (item.state == FollowUpState::Dismissed || item.state == FollowUpState::Completed) {
            continue;
        }
        if (item.dueAt <= now) {
            due.push_back(item);
        }
    }
    std::sort(due.begin(), due.end(), [](const FollowUpItem& a, const FollowUpItem& b) {
        if (a.dueAt != b.dueAt) {
            return a.dueAt < b.dueAt;
        }
        return a.id < b.id;
    });
    return due;
}

} // namespace equilorien::application
