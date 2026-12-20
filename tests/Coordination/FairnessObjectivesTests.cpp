#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/Fairness.h"
#include "Coordination/Meeting.h"

#include <map>
#include <string>
#include <vector>

using namespace equilorien::coordination;
using namespace equilorien::coordination::test;
namespace core = equilorien::core;

TEST(fairness_objectives_rank_options_differently)
{
    const std::vector<FairnessOption> options{
        {"m", "balanced maximum", {{participantId("p1"), 4.0}, {participantId("p2"), 4.0}}},
        {"s", "lowest total", {{participantId("p4"), 5.0}}},
        {"i", "equal burden", {{participantId("p1"), 5.0}, {participantId("p2"), 5.0},
                               {participantId("p3"), 5.0}, {participantId("p4"), 5.0}}}};
    const std::map<ParticipantId, double> history;

    const auto minMax = chooseFairnessOption(options, history, FairnessObjective::MinMax);
    const auto minSum = chooseFairnessOption(options, history, FairnessObjective::MinSum);
    const auto minInequality = chooseFairnessOption(options, history, FairnessObjective::MinInequality);

    EXPECT_TRUE(minMax.has_value());
    EXPECT_TRUE(minSum.has_value());
    EXPECT_TRUE(minInequality.has_value());
    if (minMax && minSum && minInequality) {
        EXPECT_EQ(minMax->optionId, std::string("m"));
        EXPECT_EQ(minSum->optionId, std::string("s"));
        EXPECT_EQ(minInequality->optionId, std::string("i"));
    }
}

TEST(fairness_burden_limits_exclude_options)
{
    const std::vector<FairnessOption> options{
        {"m", "balanced maximum", {{participantId("p1"), 4.0}, {participantId("p2"), 4.0}}},
        {"s", "lowest total", {{participantId("p4"), 5.0}}},
        {"i", "equal burden", {{participantId("p1"), 5.0}, {participantId("p2"), 5.0},
                               {participantId("p3"), 5.0}, {participantId("p4"), 5.0}}}};
    const std::map<ParticipantId, double> history;

    const auto capped = chooseFairnessOption(options, history, FairnessObjective::MinMax,
                                             BurdenLimits{{participantId("p1"), 3.5}});
    EXPECT_TRUE(capped.has_value());
    if (capped) {
        EXPECT_EQ(capped->optionId, std::string("s"));
    }

    const auto impossible = chooseFairnessOption(
        options, history, FairnessObjective::MinMax,
        BurdenLimits{{participantId("p1"), 3.5}, {participantId("p4"), 4.0}});
    EXPECT_FALSE(impossible.has_value());
}

TEST(meeting_fair_mode_uses_the_selected_objective)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    const auto bo = makeParticipant("bo", "Bo");
    addParticipant(world, ana);
    addParticipant(world, bo);

    markState(world, ana.id, span(2026, 3, 2, 9, 0, 60), AvailabilityState::Preferred);
    markState(world, bo.id, span(2026, 3, 2, 9, 0, 60), AvailabilityState::Inconvenient);
    markState(world, ana.id, span(2026, 3, 2, 10, 0, 60), AvailabilityState::Available);
    markState(world, bo.id, span(2026, 3, 2, 10, 0, 60), AvailabilityState::Available);
    markState(world, ana.id, span(2026, 3, 2, 11, 0, 60), AvailabilityState::Available);
    markState(world, bo.id, span(2026, 3, 2, 11, 0, 60), AvailabilityState::Preferred);

    MeetingRequest request;
    request.searchWindow = span(2026, 3, 2, 9, 0, 180);
    request.possibleDurations = {Duration::fromMinutes(60)};
    request.granularity = std::chrono::minutes{60};
    request.mode = SchedulingMode::Fair;
    request.required = {{ana.id, {}}, {bo.id, {}}};
    request.historicalBurden = {{ana.id, 10.0}, {bo.id, 0.0}};

    request.fairnessObjective = FairnessObjective::MinMax;
    const auto minMax = optimizeMeeting(request, world, utcZone());
    EXPECT_FALSE(minMax.alternatives.empty());
    if (!minMax.alternatives.empty()) {
        EXPECT_EQ(minMax.alternatives.front().interval.begin(), utc(2026, 3, 2, 9, 0));
    }

    request.fairnessObjective = FairnessObjective::MinSum;
    const auto minSum = optimizeMeeting(request, world, utcZone());
    EXPECT_FALSE(minSum.alternatives.empty());
    if (!minSum.alternatives.empty()) {
        EXPECT_EQ(minSum.alternatives.front().interval.begin(), utc(2026, 3, 2, 11, 0));
    }

    request.fairnessObjective = FairnessObjective::MinInequality;
    const auto minInequality = optimizeMeeting(request, world, utcZone());
    EXPECT_FALSE(minInequality.alternatives.empty());
    if (!minInequality.alternatives.empty()) {
        EXPECT_EQ(minInequality.alternatives.front().interval.begin(), utc(2026, 3, 2, 9, 0));
    }

    // A cap below the accumulated burden of two candidates leaves only the
    // first slot, even for the objective that would otherwise prefer the last.
    request.fairnessObjective = FairnessObjective::MinSum;
    request.maximumBurden = {{ana.id, 10.5}};
    const auto capped = optimizeMeeting(request, world, utcZone());
    EXPECT_FALSE(capped.alternatives.empty());
    if (!capped.alternatives.empty()) {
        EXPECT_EQ(capped.alternatives.front().interval.begin(), utc(2026, 3, 2, 9, 0));
    }
}
