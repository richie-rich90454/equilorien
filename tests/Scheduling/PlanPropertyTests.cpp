// Properties of constructed schedules: any plan the scheduler emits for a
// feasible input must pass the independent validator without hard errors,
// locked commitments must stay untouched, and the validator must reject a plan
// that the constructor did not produce. Fixed seed for reproducibility.

#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <cstdint>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::testing;

namespace {

class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return state_ >> 33;
    }

    int range(int low, int high) { return low + static_cast<int>(next() % static_cast<std::uint64_t>(high - low + 1)); }

private:
    std::uint64_t state_;
};

scheduling::Activity activity(std::string id, int minutes)
{
    scheduling::Activity result;
    result.id = std::move(id);
    result.remainingEffort = core::Duration::fromMinutes(minutes);
    result.minSessionLength = core::Duration::fromMinutes(15);
    result.participantIds = {"p"};
    return result;
}

} // namespace

TEST(constructed_plans_pass_independent_validation)
{
    Rng rng{0x5CED};
    for (int instance = 0; instance < 150; ++instance) {
        scheduling::SchedulingInput input;
        input.horizon = span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
        input.availabilityWindows = {span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18))};

        // Consume up to three hours with immovable commitments.
        core::Instant cursor = utc(2026, 3, 2, 8);
        const int commitments = rng.range(0, 3);
        for (int i = 0; i < commitments; ++i) {
            const int length = rng.range(15, 45);
            const core::Instant end = cursor + std::chrono::minutes(length);
            if (rng.range(0, 2) == 0) {
                input.fixedEvents.push_back({"event-" + std::to_string(i), "event", span(cursor, end), {"p"}, false});
            } else if (rng.range(0, 1) == 0) {
                input.lockedEntries.push_back(
                    {"lock-" + std::to_string(i), "", span(cursor, end), {"p"}, {}, true});
            } else {
                input.protectedWindows.push_back({"protect-" + std::to_string(i), span(cursor, end), "focus", true});
            }
            cursor = end + std::chrono::minutes(15);
        }

        // At most four hours of work, always inside what remains.
        int totalMinutes = 0;
        const int activityCount = rng.range(1, 3);
        for (int i = 0; i < activityCount; ++i) {
            const int minutes = rng.range(15, 60);
            totalMinutes += minutes;
            input.activities.push_back(activity("A" + std::to_string(i), minutes));
        }
        if (totalMinutes > 240) {
            continue;
        }

        const auto built = scheduling::buildSchedule(input);
        EXPECT_TRUE(built.hasValue());
        if (!built.hasValue()) {
            continue;
        }
        const auto report = scheduling::validatePlan(input, built.value());
        EXPECT_FALSE(report.hasErrors());
        if (report.hasErrors()) {
            for (const auto& issue : report.issues) {
                if (issue.severity == scheduling::IssueSeverity::Error) {
                    std::cerr << "    instance " << instance << ": " << issue.code << " " << issue.message << "\n";
                }
            }
        }

        // Locked commitments are never moved or overlapped.
        for (const auto& locked : input.lockedEntries) {
            for (const auto& session : built.value().sessions) {
                EXPECT_FALSE(session.interval.overlaps(locked.interval));
            }
        }
        // Every session lies inside the horizon and the declared availability.
        for (const auto& session : built.value().sessions) {
            EXPECT_TRUE(session.interval.begin() >= input.horizon.begin());
            EXPECT_TRUE(session.interval.end() <= input.horizon.end());
        }
    }
}

TEST(validator_is_independent_of_construction)
{
    scheduling::SchedulingInput input;
    input.horizon = span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    input.availabilityWindows = {span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18))};
    input.activities = {activity("A", 60)};

    const auto built = scheduling::buildSchedule(input);
    EXPECT_TRUE(built.hasValue());
    if (!built.hasValue()) {
        return;
    }
    EXPECT_FALSE(scheduling::validatePlan(input, built.value()).hasErrors());

    // Removing the session breaks effort accounting even though nothing else
    // changed; the validator must notice.
    scheduling::Plan emptied = built.value();
    emptied.sessions.clear();
    const auto report = scheduling::validatePlan(input, emptied);
    EXPECT_TRUE(report.hasErrors());
}

TEST(validator_rejects_a_session_placed_over_a_locked_commitment)
{
    scheduling::SchedulingInput input;
    input.horizon = span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    input.activities = {activity("A", 60)};
    input.lockedEntries.push_back({"lock", "", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, {}, true});

    scheduling::Plan plan;
    scheduling::PlanSession session;
    session.id = "A#0";
    session.activityId = "A";
    session.interval = span(utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10, 30));
    session.participantIds = {"p"};
    session.effort = core::Duration::fromMinutes(60);
    plan.sessions = {session};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
}
