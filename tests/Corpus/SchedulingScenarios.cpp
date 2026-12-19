// Scheduling scenarios: fixed commitments, flexible work, repair after
// external changes, recurrence and honest infeasibility reporting.

#include "CorpusHelpers.h"
#include "CorpusManifest.h"

#include "Scheduling/Recurrence.h"
#include "Scheduling/Repair.h"
#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::corpus;
namespace scheduling = equilorien::scheduling;
namespace core = equilorien::core;

namespace {

scheduling::SchedulingInput baseInput()
{
    scheduling::SchedulingInput input;
    input.horizon = span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17))};
    return input;
}

scheduling::Activity makeActivity(std::string id, core::Duration effort,
                                  std::vector<std::string> participants = {"p"})
{
    scheduling::Activity activity;
    activity.id = std::move(id);
    activity.remainingEffort = effort;
    activity.minSessionLength = core::Duration::fromMinutes(5);
    activity.participantIds = std::move(participants);
    return activity;
}

scheduling::PlanSession makeSession(std::string id, std::string activityId, core::Instant begin,
                                    core::Instant end, std::vector<std::string> participants = {"p"},
                                    std::vector<std::string> resources = {})
{
    scheduling::PlanSession session;
    session.id = std::move(id);
    session.activityId = std::move(activityId);
    session.interval = span(begin, end);
    session.participantIds = std::move(participants);
    session.resourceIds = std::move(resources);
    session.effort = session.interval.duration();
    return session;
}

bool anyOverlap(const scheduling::Plan& plan, core::Interval interval)
{
    for (const scheduling::PlanSession& session : plan.sessions) {
        if (session.interval.overlaps(interval)) {
            return true;
        }
    }
    return false;
}

core::Duration effortOf(const scheduling::Plan& plan, const std::string& activityId)
{
    core::Duration total;
    for (const scheduling::PlanSession& session : plan.sessions) {
        if (session.activityId == activityId) {
            total += session.effort;
        }
    }
    return total;
}

scheduling::SchedulingInput repairInput()
{
    scheduling::SchedulingInput input;
    input.horizon = span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17));
    input.activities = {makeActivity("A", core::Duration::fromMinutes(120)),
                        makeActivity("B", core::Duration::fromMinutes(120))};
    return input;
}

scheduling::ScheduleChange change(scheduling::ChangeKind kind, std::string entityId,
                                  core::Duration delta = {})
{
    scheduling::ScheduleChange result;
    result.kind = kind;
    result.entityId = std::move(entityId);
    result.delta = delta;
    return result;
}

// --- recurrence fixtures ----------------------------------------------------

int daysInMonth(int year, int month)
{
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (month == 2 && leap) {
        return 29;
    }
    return kDays[month - 1];
}

core::LocalDate lastSunday(int year, int month)
{
    const core::LocalDate last{year, month, daysInMonth(year, month)};
    return last.addDays(-(last.isoWeekday() % 7));
}

std::chrono::minutes offsetFor(core::LocalDate date)
{
    const core::LocalDate dstStart = lastSunday(date.year, 3);
    const core::LocalDate dstEnd = lastSunday(date.year, 10);
    const bool summer = date >= dstStart && date < dstEnd;
    return summer ? std::chrono::minutes(120) : std::chrono::minutes(60);
}

// Minimal DST-aware zone: UTC+1 in winter, UTC+2 in summer. Enough to prove
// that occurrences stay anchored to local wall-clock time.
class TestDstConverter final : public core::TimeZoneConverter {
public:
    [[nodiscard]] std::optional<core::Instant> toInstant(const core::ZonedDateTime& local) const override
    {
        const auto offset = offsetFor(local.date);
        const auto seconds = local.date.toEpochDays() * 86400 + local.time.hour * 3600
            + local.time.minute * 60 + local.time.second;
        return core::Instant(std::chrono::seconds(seconds) - offset);
    }

    [[nodiscard]] core::ZonedDateTime toLocal(core::Instant instant, const std::string&) const override
    {
        for (const auto offset : {std::chrono::minutes(60), std::chrono::minutes(120)}) {
            const auto shifted = instant + offset;
            const auto sinceEpoch = shifted.time_since_epoch();
            const auto days = std::chrono::duration_cast<std::chrono::days>(sinceEpoch);
            const auto remainder = sinceEpoch - days;
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(remainder).count();
            const core::LocalDate date = core::LocalDate::fromEpochDays(days.count());
            if (offsetFor(date) == offset) {
                return core::ZonedDateTime{
                    date,
                    core::LocalTime{static_cast<int>(seconds / 3600), static_cast<int>((seconds % 3600) / 60),
                                    static_cast<int>(seconds % 60)},
                    "test/dst"};
            }
        }
        return core::ZonedDateTime{};
    }

    [[nodiscard]] bool isValidZone(const std::string&) const override { return true; }
};

scheduling::RecurrenceRule weeklyRule(int hour, int minute)
{
    scheduling::RecurrenceRule rule;
    rule.frequency = scheduling::RecurrenceFrequency::Weekly;
    rule.timeOfDay = core::LocalTime{hour, minute, 0};
    rule.timeZoneId = "UTC";
    return rule;
}

} // namespace

CORPUS_SCENARIO(scheduling_fixed_meeting_vs_flexible_work, "scheduling",
                "A 09:00-10:00 fixed meeting inside a 09:00-17:00 availability window; 60 minutes of flexible "
                "work.",
                "The flexible work is placed around the fixed commitment (10:00-11:00) and the independent "
                "validator finds no overlap or participant conflict.",
                std::nullopt, {
                    auto input = baseInput();
                    input.fixedEvents.push_back(
                        {"e1", "standup", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, false});
                    input.activities = {makeActivity("A", core::Duration::fromMinutes(60))};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_EQ(plan.value().status, core::SolverStatus::FeasibleHeuristic);
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{1});
                    if (!plan.value().sessions.empty()) {
                        EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 10));
                        EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 2, 11));
                    }
                    EXPECT_FALSE(scheduling::validatePlan(input, plan.value()).hasErrors());
                })

CORPUS_SCENARIO(scheduling_five_minute_registration, "scheduling",
                "A five-minute irreversible registration with a minimum session of five minutes, first with a "
                "five-minute gap before the horizon end, then with the whole day blocked.",
                "The five-minute slot is used exactly (16:55-17:00); when no slot exists the activity is "
                "reported unallocated instead of silently disappearing.",
                std::nullopt, {
                    auto input = baseInput();
                    input.fixedEvents.push_back(
                        {"e1", "day", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 16, 55)), {"p"}, false});
                    scheduling::Activity registration = makeActivity("register", core::Duration::fromMinutes(5));
                    registration.minSessionLength = core::Duration::fromMinutes(5);
                    input.activities = {registration};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{1});
                    if (!plan.value().sessions.empty()) {
                        EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 16, 55));
                        EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 2, 17));
                    }

                    auto blocked = baseInput();
                    blocked.fixedEvents.push_back(
                        {"e1", "day", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17)), {"p"}, false});
                    blocked.activities = {registration};
                    const auto blockedPlan = scheduling::buildSchedule(blocked);
                    EXPECT_TRUE(blockedPlan.hasValue());
                    EXPECT_TRUE(blockedPlan.value().sessions.empty());
                    EXPECT_EQ(blockedPlan.value().unallocated.size(), std::size_t{1});
                    EXPECT_TRUE(blockedPlan.value().status == core::SolverStatus::Infeasible
                                || blockedPlan.value().status == core::SolverStatus::NoFeasibleWithinLimit);
                })

CORPUS_SCENARIO(scheduling_insufficient_time, "scheduling",
                "120 minutes of work with only a 60-minute availability window and no other constraints.",
                "The plan never claims success: it reports a non-success status, and placed effort plus the "
                "reported unallocated remainder equals the original 120 minutes, so nothing is silently lost.",
                std::nullopt, {
                    auto input = baseInput();
                    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10))};
                    input.activities = {makeActivity("A", core::Duration::fromMinutes(120))};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_TRUE(plan.value().status == core::SolverStatus::Infeasible
                                || plan.value().status == core::SolverStatus::NoFeasibleWithinLimit);
                    EXPECT_EQ(plan.value().unallocated.size(), std::size_t{1});
                    core::Duration placed;
                    for (const auto& session : plan.value().sessions) {
                        placed += session.effort;
                    }
                    if (!plan.value().unallocated.empty()) {
                        EXPECT_EQ(placed + plan.value().unallocated[0].remaining,
                                  core::Duration::fromMinutes(120));
                        EXPECT_FALSE(plan.value().unallocated[0].reason.empty());
                    }
                })

CORPUS_SCENARIO(scheduling_setup_time, "scheduling",
                "A 60-minute activity requiring 30 minutes of setup, after a fixed 09:00-10:00 meeting.",
                "Setup is reserved before the session, so it begins at 10:30, not 10:00.",
                std::nullopt, {
                    auto input = baseInput();
                    input.fixedEvents.push_back(
                        {"e1", "standup", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, false});
                    scheduling::Activity activity = makeActivity("A", core::Duration::fromMinutes(60));
                    activity.setupBuffer = core::Duration::fromMinutes(30);
                    input.activities = {activity};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{1});
                    if (!plan.value().sessions.empty()) {
                        EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 10, 30));
                        EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 2, 11, 30));
                    }
                })

CORPUS_SCENARIO(scheduling_contiguous_requirement, "scheduling",
                "A contiguous-only 120-minute activity with windows 09:00-10:00 and 11:00-13:00, then the same "
                "activity requiring 180 minutes.",
                "The activity is never split across the gap: it takes 11:00-13:00 as one session; when 180 "
                "minutes cannot fit contiguously it is reported infeasible with the work unallocated.",
                std::nullopt, {
                    auto input = baseInput();
                    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)),
                                                 span(utc(2026, 3, 2, 11), utc(2026, 3, 2, 13))};
                    scheduling::Activity activity = makeActivity("A", core::Duration::fromMinutes(120));
                    activity.contiguousOnly = true;
                    input.activities = {activity};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{1});
                    if (!plan.value().sessions.empty()) {
                        EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 11));
                        EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 2, 13));
                    }

                    auto impossible = input;
                    impossible.activities[0].remainingEffort = core::Duration::fromMinutes(180);
                    const auto infeasible = scheduling::buildSchedule(impossible);
                    EXPECT_TRUE(infeasible.hasValue());
                    EXPECT_EQ(infeasible.value().status, core::SolverStatus::Infeasible);
                    EXPECT_EQ(infeasible.value().unallocated.size(), std::size_t{1});
                })

CORPUS_SCENARIO(scheduling_collectively_infeasible_tasks, "scheduling",
                "Two 120-minute activities both needing the same capacity-1 resource in a 120-minute horizon.",
                "One task is placed and the other is honestly unallocated; because the scheduler merely could "
                "not place it, the status is NoFeasibleWithinLimit, never Infeasible.",
                std::nullopt, {
                    scheduling::SchedulingInput input;
                    input.horizon = span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 11));
                    input.resources = {{"r", "room", 1, {}}};
                    scheduling::Activity first = makeActivity("A", core::Duration::fromMinutes(120), {});
                    scheduling::Activity second = makeActivity("B", core::Duration::fromMinutes(120), {});
                    first.requiredResourceIds = {"r"};
                    second.requiredResourceIds = {"r"};
                    input.activities = {first, second};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_EQ(plan.value().status, core::SolverStatus::NoFeasibleWithinLimit);
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{1});
                    EXPECT_EQ(plan.value().unallocated.size(), std::size_t{1});
                })

CORPUS_SCENARIO(scheduling_locked_entries, "scheduling",
                "A locked 09:00-10:00 entry and 60 minutes of flexible work.",
                "Locked time is excluded from free windows (the session starts at 10:00) and the validator "
                "finds no locked-commitment violation.",
                std::nullopt, {
                    auto input = baseInput();
                    input.lockedEntries.push_back(
                        {"lock1", "", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, {}, true});
                    input.activities = {makeActivity("A", core::Duration::fromMinutes(60))};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{1});
                    if (!plan.value().sessions.empty()) {
                        EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 10));
                    }
                    EXPECT_FALSE(scheduling::validatePlan(input, plan.value()).hasErrors());
                })

CORPUS_SCENARIO(scheduling_cancellation, "scheduling",
                "A plan for two 120-minute activities; activity B is cancelled.",
                "B keeps zero effort in the repaired plan, a change is proposed, and the repaired plan passes "
                "the independent validator.",
                std::nullopt, {
                    const auto input = repairInput();
                    const auto incumbent = scheduling::buildSchedule(input);
                    EXPECT_TRUE(incumbent.hasValue());

                    scheduling::RepairRequest request;
                    request.input = input;
                    request.incumbent = incumbent.value();
                    request.changes = {change(scheduling::ChangeKind::Cancellation, "B")};

                    const auto result = scheduling::repairPlan(request);
                    EXPECT_TRUE(result.hasValue());
                    EXPECT_TRUE(result.value().proposed);
                    EXPECT_EQ(effortOf(result.value().plan, "B"), core::Duration::zero());
                    EXPECT_FALSE(scheduling::validatePlan(result.value().input, result.value().plan).hasErrors());
                })

CORPUS_SCENARIO(scheduling_overrun, "scheduling",
                "Activity B overruns by 60 minutes after the plan was made.",
                "The repaired plan keeps the freeze horizon, gives B 180 minutes in total and remains valid.",
                std::nullopt, {
                    const auto input = repairInput();
                    const auto incumbent = scheduling::buildSchedule(input);
                    EXPECT_TRUE(incumbent.hasValue());

                    scheduling::RepairRequest request;
                    request.input = input;
                    request.incumbent = incumbent.value();
                    request.freeze.freezeUntil = utc(2026, 3, 2, 12);
                    request.changes = {change(scheduling::ChangeKind::Overrun, "B",
                                              core::Duration::fromMinutes(60))};

                    const auto result = scheduling::repairPlan(request);
                    EXPECT_TRUE(result.hasValue());
                    EXPECT_TRUE(result.value().proposed);
                    EXPECT_EQ(effortOf(result.value().plan, "B"), core::Duration::fromMinutes(180));
                    EXPECT_FALSE(scheduling::validatePlan(result.value().input, result.value().plan).hasErrors());
                })

CORPUS_SCENARIO(scheduling_early_completion, "scheduling",
                "Activity B is finished 60 minutes early.",
                "The repaired plan reduces B to 60 minutes and remains valid.",
                std::nullopt, {
                    const auto input = repairInput();
                    const auto incumbent = scheduling::buildSchedule(input);
                    EXPECT_TRUE(incumbent.hasValue());

                    scheduling::RepairRequest request;
                    request.input = input;
                    request.incumbent = incumbent.value();
                    request.changes = {change(scheduling::ChangeKind::EarlyCompletion, "B",
                                              core::Duration::fromMinutes(60))};

                    const auto result = scheduling::repairPlan(request);
                    EXPECT_TRUE(result.hasValue());
                    EXPECT_TRUE(result.value().proposed);
                    EXPECT_EQ(effortOf(result.value().plan, "B"), core::Duration::fromMinutes(60));
                    EXPECT_FALSE(scheduling::validatePlan(result.value().input, result.value().plan).hasErrors());
                })

CORPUS_SCENARIO(scheduling_protected_free_time, "scheduling",
                "A 120-minute activity in a 09:00-12:00 window with a 09:00-10:00 protected block, first hard "
                "then soft.",
                "A hard protected window is never scheduled over (the work splits around it); a soft one may "
                "be, but only with a reported positive soft cost.",
                std::nullopt, {
                    auto input = baseInput();
                    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12))};
                    input.protectedWindows.push_back(
                        {"w1", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), "focus", true});
                    input.activities = {makeActivity("A", core::Duration::fromMinutes(120))};

                    const auto hard = scheduling::buildSchedule(input);
                    EXPECT_TRUE(hard.hasValue());
                    EXPECT_FALSE(anyOverlap(hard.value(), span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10))));
                    core::Duration hardEffort;
                    for (const auto& session : hard.value().sessions) {
                        hardEffort += session.effort;
                    }
                    EXPECT_EQ(hardEffort, core::Duration::fromMinutes(120));

                    input.protectedWindows[0].hard = false;
                    input.constraints.push_back({"c1", scheduling::ConstraintKind::ProtectedTime, {"w1"}, "user",
                                                 scheduling::ConstraintStrength::Soft, {}, 2.0,
                                                 scheduling::UnsatisfiedBehavior::Penalize});
                    const auto soft = scheduling::buildSchedule(input);
                    EXPECT_TRUE(soft.hasValue());
                    EXPECT_TRUE(soft.value().softCost > 0.0);
                })

CORPUS_SCENARIO(scheduling_cross_midnight, "scheduling",
                "A 180-minute activity with a 22:00-02:00 window spanning midnight inside a 21:00-06:00 "
                "horizon.",
                "Interval arithmetic crosses the date boundary: one session 22:00-01:00.",
                std::nullopt, {
                    auto input = baseInput();
                    input.horizon = span(utc(2026, 3, 2, 21), utc(2026, 3, 3, 6));
                    input.availabilityWindows = {span(utc(2026, 3, 2, 22), utc(2026, 3, 3, 2))};
                    input.activities = {makeActivity("A", core::Duration::fromMinutes(180))};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{1});
                    if (!plan.value().sessions.empty()) {
                        EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 22));
                        EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 3, 1));
                    }
                })

CORPUS_SCENARIO(scheduling_dst_recurrence, "scheduling",
                "A weekly 16:00 local commitment in a zone that switches from UTC+1 to UTC+2 on the last Sunday "
                "of March.",
                "Every occurrence stays at 16:00 local time, and the week containing the spring transition is "
                "167 hours long instead of 168.",
                "6 occurrences, one 167-hour gap", {
                    auto rule = weeklyRule(16, 0);
                    rule.timeZoneId = "test/dst";
                    rule.until = core::LocalDate{2026, 4, 6};
                    const TestDstConverter converter;
                    scheduling::ExpansionLimits limits;
                    limits.horizon = span(utc(2026, 3, 1), utc(2026, 4, 30));

                    const auto result = scheduling::expandRecurrence(
                        rule, core::LocalDate{2026, 3, 2}, core::Duration::fromMinutes(60), converter, limits);
                    EXPECT_TRUE(result.hasValue());
                    if (!result.hasValue()) {
                        return;
                    }
                    const auto& occurrences = result.value();
                    EXPECT_EQ(occurrences.size(), std::size_t{6});
                    for (const auto& occurrence : occurrences) {
                        EXPECT_EQ(converter.toLocal(occurrence.interval.begin(), "test/dst").time.hour, 16);
                    }
                    EXPECT_EQ(occurrences[4].interval.begin() - occurrences[3].interval.begin(),
                              std::chrono::hours(167));
                })

CORPUS_SCENARIO(scheduling_alternating_weeks, "scheduling",
                "A weekly recurrence with interval 2 starting Monday 2026-03-02 and ending 2026-03-31.",
                "Occurrences are exactly one week apart every other week: 03-02, 03-16 and 03-30.",
                "3 occurrences on 03-02, 03-16, 03-30", {
                    auto rule = weeklyRule(10, 0);
                    rule.interval = 2;
                    rule.until = core::LocalDate{2026, 3, 31};
                    const core::FixedOffsetZoneConverter converter;
                    scheduling::ExpansionLimits limits;
                    limits.horizon = span(utc(2026, 3, 1), utc(2026, 4, 30));

                    const auto result = scheduling::expandRecurrence(
                        rule, core::LocalDate{2026, 3, 2}, core::Duration::fromMinutes(60), converter, limits);
                    EXPECT_TRUE(result.hasValue());
                    if (!result.hasValue()) {
                        return;
                    }
                    EXPECT_EQ(result.value().size(), std::size_t{3});
                    const std::vector<core::LocalDate> expected{
                        {2026, 3, 2}, {2026, 3, 16}, {2026, 3, 30}};
                    for (std::size_t i = 0; i < expected.size() && i < result.value().size(); ++i) {
                        EXPECT_EQ(result.value()[i].nominalDate, expected[i]);
                    }
                })

CORPUS_SCENARIO(scheduling_recurrence_exception, "scheduling",
                "A weekly recurrence with 03-09 as an exception and 03-16 overridden to 03-17.",
                "The exception removes one occurrence and the override moves another: 3 occurrences remain, "
                "the second is marked moved and lands on 03-17.",
                "3 occurrences; second moved to 03-17", {
                    auto rule = weeklyRule(16, 0);
                    rule.until = core::LocalDate{2026, 3, 23};
                    rule.exceptions = {core::LocalDate{2026, 3, 9}};
                    rule.overrides = {{core::LocalDate{2026, 3, 16}, core::LocalDate{2026, 3, 17}}};
                    const core::FixedOffsetZoneConverter converter;
                    scheduling::ExpansionLimits limits;
                    limits.horizon = span(utc(2026, 3, 1), utc(2026, 4, 1));

                    const auto result = scheduling::expandRecurrence(
                        rule, core::LocalDate{2026, 3, 2}, core::Duration::fromMinutes(60), converter, limits);
                    EXPECT_TRUE(result.hasValue());
                    if (!result.hasValue()) {
                        return;
                    }
                    const auto& occurrences = result.value();
                    EXPECT_EQ(occurrences.size(), std::size_t{3});
                    if (occurrences.size() == 3) {
                        EXPECT_EQ(occurrences[0].nominalDate, (core::LocalDate{2026, 3, 2}));
                        EXPECT_EQ(occurrences[1].nominalDate, (core::LocalDate{2026, 3, 16}));
                        EXPECT_TRUE(occurrences[1].moved);
                        EXPECT_EQ(converter.toLocal(occurrences[1].interval.begin(), "UTC").date,
                                  (core::LocalDate{2026, 3, 17}));
                        EXPECT_EQ(occurrences[2].nominalDate, (core::LocalDate{2026, 3, 23}));
                    }
                })

CORPUS_SCENARIO(scheduling_deadline_infeasible, "scheduling",
                "A 120-minute activity whose deadline (08:30) precedes the first available minute (09:00).",
                "No session is invented and the plan reports Infeasible with the activity unallocated.",
                std::nullopt, {
                    auto input = baseInput();
                    scheduling::Activity activity = makeActivity("A", core::Duration::fromMinutes(120));
                    activity.deadline = utc(2026, 3, 2, 8, 30);
                    input.activities = {activity};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    EXPECT_EQ(plan.value().status, core::SolverStatus::Infeasible);
                    EXPECT_TRUE(plan.value().sessions.empty());
                    EXPECT_EQ(plan.value().unallocated.size(), std::size_t{1});
                })

CORPUS_SCENARIO(scheduling_validator_catches_tampering, "scheduling",
                "A hand-built plan that schedules work inside a locked entry and past a deadline.",
                "The independent validator rejects the tampered plan with locked-commitment and deadline issues, "
                "so the solver is not its own only authority.",
                std::nullopt, {
                    auto input = baseInput();
                    input.activities = {makeActivity("A", core::Duration::fromMinutes(60))};
                    input.activities[0].deadline = utc(2026, 3, 2, 10);
                    input.lockedEntries.push_back(
                        {"lock1", "", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, {}, true});

                    scheduling::Plan tampered;
                    tampered.sessions = {
                        makeSession("A#0", "A", utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10, 30))};
                    const auto report = scheduling::validatePlan(input, tampered);
                    EXPECT_TRUE(report.hasErrors());
                    bool locked = false;
                    bool deadline = false;
                    for (const auto& issue : report.issues) {
                        locked = locked || issue.code == "locked-commitment";
                        deadline = deadline || issue.code == "deadline";
                    }
                    EXPECT_TRUE(locked);
                    EXPECT_TRUE(deadline);
                })
