#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/Meeting.h"

#include <algorithm>
#include <chrono>
#include <string>

using namespace equilorien::coordination;
using namespace equilorien::coordination::test;
namespace core = equilorien::core;

namespace {

bool hasReason(const MeetingCandidate& candidate, const std::string& needle)
{
    return std::any_of(candidate.reasons.begin(), candidate.reasons.end(),
                       [&](const std::string& reason) { return reason.find(needle) != std::string::npos; });
}

MeetingRequest baseRequest(Interval window)
{
    MeetingRequest request;
    request.searchWindow = window;
    request.possibleDurations = {Duration::fromMinutes(60)};
    request.granularity = std::chrono::minutes{30};
    return request;
}

} // namespace

TEST(meeting_full_attendance_requires_everyone)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    const auto bo = makeParticipant("bo", "Bo");
    addParticipant(world, ana);
    addParticipant(world, bo);
    markAvailable(world, ana.id, span(2026, 3, 2, 9, 0, 120));
    markAvailable(world, bo.id, span(2026, 3, 2, 10, 0, 120));

    MeetingRequest request = baseRequest(span(2026, 3, 2, 8, 0, 600));
    request.required.push_back(RequiredParticipant{ana.id, {}});
    request.required.push_back(RequiredParticipant{bo.id, {}});
    const auto plan = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(plan.status, core::SolverStatus::FeasibleHeuristic);
    EXPECT_FALSE(plan.alternatives.empty());
    if (!plan.alternatives.empty()) {
        EXPECT_EQ(plan.alternatives.front().interval.begin(), utc(2026, 3, 2, 10, 0));
        EXPECT_EQ(plan.alternatives.front().attending.size(), 2u);
    }

    const auto clara = makeParticipant("clara", "Clara");
    addParticipant(world, clara);
    request.required.push_back(RequiredParticipant{clara.id, {}});
    const auto impossible = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(impossible.status, core::SolverStatus::NoFeasibleWithinLimit);
    EXPECT_TRUE(impossible.alternatives.empty());
}

TEST(meeting_quorum_allows_a_partial_group)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    const auto bo = makeParticipant("bo", "Bo");
    const auto clara = makeParticipant("clara", "Clara");
    addParticipant(world, ana);
    addParticipant(world, bo);
    addParticipant(world, clara);
    markAvailable(world, ana.id, span(2026, 3, 2, 10, 0, 60));
    markAvailable(world, bo.id, span(2026, 3, 2, 10, 0, 60));
    markState(world, clara.id, span(2026, 3, 2, 9, 0, 480), AvailabilityState::Unavailable);

    MeetingRequest request = baseRequest(span(2026, 3, 2, 8, 0, 600));
    request.required.push_back(RequiredParticipant{ana.id, {}});
    request.required.push_back(RequiredParticipant{bo.id, {}});
    request.required.push_back(RequiredParticipant{clara.id, {}});
    request.mode = SchedulingMode::Quorum;
    request.minimumQuorum = 2;

    const auto plan = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(plan.status, core::SolverStatus::FeasibleHeuristic);
    EXPECT_FALSE(plan.alternatives.empty());
    if (!plan.alternatives.empty()) {
        EXPECT_EQ(plan.alternatives.front().attending.size(), 2u);
        EXPECT_TRUE(hasReason(plan.alternatives.front(), "quorum 2/3"));
    }
}

TEST(meeting_incompatible_time_zones_are_explained)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana", "Europe/Berlin");
    const auto bo = makeParticipant("bo", "Bo", "Asia/Tokyo");
    addParticipant(world, ana);
    addParticipant(world, bo);

    const auto berlin = zone(60);
    const auto tokyo = zone(9 * 60);
    const LocalDate day{2026, 3, 2};
    addSubmission(world, submission("ana-availability", ana.id,
                                    {entry(localSpan(day, LocalTime{9, 0, 0}, LocalTime{17, 0, 0}, berlin,
                                                     "Europe/Berlin"),
                                           AvailabilityState::Available)},
                                    "Europe/Berlin"));
    addSubmission(world, submission("bo-availability", bo.id,
                                    {entry(localSpan(day, LocalTime{9, 0, 0}, LocalTime{17, 0, 0}, tokyo,
                                                     "Asia/Tokyo"),
                                           AvailabilityState::Available)},
                                    "Asia/Tokyo"));

    MeetingRequest request = baseRequest(Interval(utc(2026, 3, 1, 0, 0), utc(2026, 3, 3, 0, 0)));
    request.required.push_back(RequiredParticipant{ana.id, {}});
    request.required.push_back(RequiredParticipant{bo.id, {}});
    const auto plan = optimizeMeeting(request, world, berlin);
    EXPECT_EQ(plan.status, core::SolverStatus::NoFeasibleWithinLimit);
    EXPECT_TRUE(plan.alternatives.empty());
    EXPECT_TRUE(plan.explanation.find("Time zones involved") != std::string::npos);
    EXPECT_TRUE(plan.explanation.find("Asia/Tokyo") != std::string::npos);
}

TEST(meeting_negotiable_commitment_is_never_moved_automatically)
{
    CoordinationWorld world;
    auto ana = makeParticipant("ana", "Ana");
    RecurringCommitment commitment;
    commitment.id = "club";
    commitment.description = "chess club";
    commitment.window = WeeklyAvailabilityWindow{1, LocalTime{10, 0, 0}, LocalTime{11, 0, 0}};
    commitment.negotiable = true;
    commitment.approvedToMove = false;
    ana.commitments.push_back(commitment);
    addParticipant(world, ana);
    markAvailable(world, ana.id, span(2026, 3, 2, 10, 0, 60));

    MeetingRequest request = baseRequest(span(2026, 3, 2, 10, 0, 60));
    request.required.push_back(RequiredParticipant{ana.id, {}});

    const auto strict = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(strict.status, core::SolverStatus::NoFeasibleWithinLimit);

    request.mode = SchedulingMode::NegotiationAware;
    const auto negotiated = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(negotiated.status, core::SolverStatus::FeasibleHeuristic);
    EXPECT_FALSE(negotiated.alternatives.empty());
    if (!negotiated.alternatives.empty()) {
        EXPECT_TRUE(negotiated.alternatives.front().needsNegotiation);
        EXPECT_FALSE(negotiated.alternatives.front().negotiationSuggestions.empty());
        if (!negotiated.alternatives.front().negotiationSuggestions.empty()) {
            EXPECT_TRUE(negotiated.alternatives.front().negotiationSuggestions.front().requiresApproval);
        }
    }
    // Nothing was moved: the commitment is still there and still not approved.
    EXPECT_EQ(world.participants.front().commitments.size(), 1u);
    EXPECT_FALSE(world.participants.front().commitments.front().approvedToMove);

    world.participants.front().commitments.front().approvedToMove = true;
    const auto approved = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(approved.status, core::SolverStatus::FeasibleHeuristic);
}

TEST(meeting_unknown_availability_is_not_available)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    addParticipant(world, ana);
    markState(world, ana.id, span(2026, 3, 2, 9, 0, 480), AvailabilityState::Unknown);

    MeetingRequest request = baseRequest(span(2026, 3, 2, 9, 0, 480));
    request.required.push_back(RequiredParticipant{ana.id, {}});
    const auto plan = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(plan.status, core::SolverStatus::NoFeasibleWithinLimit);
    EXPECT_TRUE(plan.alternatives.empty());
}

TEST(meeting_least_disruptive_is_not_the_first_free_slot)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    const auto bo = makeParticipant("bo", "Bo");
    addParticipant(world, ana);
    addParticipant(world, bo);
    markState(world, ana.id, span(2026, 3, 2, 9, 0, 60), AvailabilityState::Available);
    markState(world, bo.id, span(2026, 3, 2, 9, 0, 60), AvailabilityState::Available);
    markState(world, ana.id, span(2026, 3, 2, 14, 0, 60), AvailabilityState::Preferred);
    markState(world, bo.id, span(2026, 3, 2, 14, 0, 60), AvailabilityState::Preferred);

    MeetingRequest request = baseRequest(span(2026, 3, 2, 9, 0, 420));
    request.granularity = std::chrono::minutes{60};
    request.required.push_back(RequiredParticipant{ana.id, {}});
    request.required.push_back(RequiredParticipant{bo.id, {}});

    request.mode = SchedulingMode::LeastDisruptive;
    const auto leastDisruptive = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(leastDisruptive.status, core::SolverStatus::FeasibleHeuristic);
    EXPECT_FALSE(leastDisruptive.alternatives.empty());
    if (!leastDisruptive.alternatives.empty()) {
        EXPECT_EQ(leastDisruptive.alternatives.front().interval.begin(), utc(2026, 3, 2, 14, 0));
    }

    request.mode = SchedulingMode::Urgent;
    const auto urgent = optimizeMeeting(request, world, utcZone());
    EXPECT_FALSE(urgent.alternatives.empty());
    if (!urgent.alternatives.empty()) {
        EXPECT_EQ(urgent.alternatives.front().interval.begin(), utc(2026, 3, 2, 9, 0));
    }
}
