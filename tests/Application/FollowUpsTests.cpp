#include "Application/FollowUps.h"

#include "TestHarness.h"

#include <chrono>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::application;

namespace {

core::Instant at(int year, int month, int day, int hour, int minute)
{
    using namespace std::chrono;
    const year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
                              std::chrono::day{static_cast<unsigned>(day)}};
    const auto point = sys_days{date} + hours{hour} + minutes{minute};
    return core::Instant(duration_cast<seconds>(point.time_since_epoch()));
}

} // namespace

TEST(follow_up_states_round_trip_and_reject_unknown_text)
{
    for (FollowUpState state : {FollowUpState::Pending, FollowUpState::Acknowledged,
                                FollowUpState::Dismissed, FollowUpState::Completed}) {
        const auto parsed = followUpStateFrom(toString(state));
        EXPECT_TRUE(parsed.has_value());
        if (parsed.has_value()) {
            EXPECT_TRUE(*parsed == state);
        }
    }
    EXPECT_FALSE(followUpStateFrom("archived").has_value());
}

TEST(follow_up_transitions_are_explicit)
{
    // A pending follow-up may be handled; a completed one is terminal.
    EXPECT_TRUE(canTransition(FollowUpState::Pending, FollowUpState::Acknowledged));
    EXPECT_TRUE(canTransition(FollowUpState::Pending, FollowUpState::Dismissed));
    EXPECT_TRUE(canTransition(FollowUpState::Pending, FollowUpState::Completed));
    EXPECT_TRUE(canTransition(FollowUpState::Acknowledged, FollowUpState::Completed));
    EXPECT_TRUE(canTransition(FollowUpState::Dismissed, FollowUpState::Pending));
    EXPECT_FALSE(canTransition(FollowUpState::Completed, FollowUpState::Pending));
    EXPECT_FALSE(canTransition(FollowUpState::Completed, FollowUpState::Dismissed));
    // Re-applying the same state is idempotent.
    EXPECT_TRUE(canTransition(FollowUpState::Pending, FollowUpState::Pending));
}

TEST(follow_up_recurrence_moves_daily_weekly_and_monthly)
{
    const core::Instant start = at(2026, 1, 31, 18, 30);
    EXPECT_FALSE(nextFollowUpOccurrence(start, "", 1).has_value());
    EXPECT_FALSE(nextFollowUpOccurrence(start, "daily", 0).has_value());
    EXPECT_FALSE(nextFollowUpOccurrence(start, "yearly", 1).has_value());

    const auto daily = nextFollowUpOccurrence(start, "daily", 2);
    EXPECT_TRUE(daily.has_value());
    EXPECT_EQ(daily.value(), at(2026, 2, 2, 18, 30));

    const auto weekly = nextFollowUpOccurrence(start, "weekly", 1);
    EXPECT_TRUE(weekly.has_value());
    EXPECT_EQ(weekly.value(), at(2026, 2, 7, 18, 30));

    // February has no 31st: the day is clamped and the time is kept.
    const auto monthly = nextFollowUpOccurrence(start, "monthly", 1);
    EXPECT_TRUE(monthly.has_value());
    EXPECT_EQ(monthly.value(), at(2026, 2, 28, 18, 30));

    const auto monthlyFromLeap = nextFollowUpOccurrence(at(2024, 1, 31, 9, 0), "monthly", 1);
    EXPECT_TRUE(monthlyFromLeap.has_value());
    EXPECT_EQ(monthlyFromLeap.value(), at(2024, 2, 29, 9, 0));
}

TEST(follow_up_due_selection_ignores_handled_items_and_sorts)
{
    FollowUpItem later;
    later.id = "b";
    later.dueAt = at(2026, 3, 2, 9, 0);
    FollowUpItem earlier;
    earlier.id = "a";
    earlier.dueAt = at(2026, 3, 1, 9, 0);
    FollowUpItem future;
    future.id = "c";
    future.dueAt = at(2026, 3, 5, 9, 0);
    FollowUpItem dismissed;
    dismissed.id = "d";
    dismissed.dueAt = at(2026, 2, 1, 9, 0);
    dismissed.state = FollowUpState::Dismissed;
    FollowUpItem completed;
    completed.id = "e";
    completed.dueAt = at(2026, 2, 1, 9, 0);
    completed.state = FollowUpState::Completed;

    const std::vector<FollowUpItem> all{later, earlier, future, dismissed, completed};
    const auto due = dueFollowUps(all, at(2026, 3, 3, 0, 0));
    EXPECT_EQ(due.size(), std::size_t{2});
    if (due.size() == 2) {
        EXPECT_EQ(due[0].id, std::string("a"));
        EXPECT_EQ(due[1].id, std::string("b"));
    }
}
