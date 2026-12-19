// Coordination scenarios: meetings, availability semantics, tutoring,
// fairness, rooms and club groups.

#include "CorpusHelpers.h"
#include "CorpusManifest.h"

#include "Coordination/Availability.h"
#include "Coordination/ClubGroups.h"
#include "Coordination/Fairness.h"
#include "Coordination/Meeting.h"
#include "Coordination/Reconciliation.h"
#include "Coordination/Rooms.h"
#include "Coordination/TimeUtils.h"
#include "Coordination/Tutoring.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::corpus;
namespace coordination = equilorien::coordination;
namespace core = equilorien::core;

namespace {

bool hasReason(const std::vector<std::string>& reasons, const std::string& needle)
{
    return std::any_of(reasons.begin(), reasons.end(),
                       [&](const std::string& reason) { return reason.find(needle) != std::string::npos; });
}

bool candidateHasReason(const coordination::MeetingCandidate& candidate, const std::string& needle)
{
    return hasReason(candidate.reasons, needle);
}

coordination::MeetingRequest meetingRequest(core::Interval window)
{
    coordination::MeetingRequest request;
    request.searchWindow = window;
    request.possibleDurations = {core::Duration::fromMinutes(60)};
    request.granularity = std::chrono::minutes{30};
    return request;
}

core::Interval localSpan(core::LocalDate date, core::LocalTime begin, core::LocalTime end,
                         const core::TimeZoneConverter& converter, const std::string& timeZoneId)
{
    return core::Interval(coordination::instantAt(date, begin, converter, timeZoneId),
                          coordination::instantAt(date, end, converter, timeZoneId));
}

coordination::StudentRequest studentRequest(const coordination::ParticipantId& id, std::string subject)
{
    coordination::StudentRequest request;
    request.id = id;
    request.subject = std::move(subject);
    request.preferredDuration = core::Duration::fromMinutes(60);
    request.minimumDuration = core::Duration::fromMinutes(30);
    return request;
}

coordination::TutorProfile tutorProfile(const coordination::ParticipantId& id,
                                        std::vector<std::string> subjects, int maximum = 4)
{
    coordination::TutorProfile profile;
    profile.id = id;
    profile.subjects = std::move(subjects);
    profile.maxWeeklySessions = maximum;
    return profile;
}

coordination::ClubMemberProfile member(std::string id, std::vector<std::string> skills = {})
{
    coordination::ClubMemberProfile profile;
    profile.id = coordination::participantId(std::move(id));
    profile.skills = std::move(skills);
    return profile;
}

class RecordingScheduler final : public coordination::PersonalSchedulerPort {
public:
    void offerFreedIntervals(const std::vector<coordination::FreedIntervalOffer>& value) override
    {
        offers.insert(offers.end(), value.begin(), value.end());
    }
    void proposeReschedule(const std::string& sourceEventId, const core::Interval& interval) override
    {
        rescheduledEvent = sourceEventId;
        rescheduled = interval;
    }

    std::vector<coordination::FreedIntervalOffer> offers;
    std::optional<core::Interval> rescheduled;
    std::string rescheduledEvent;
};

} // namespace

CORPUS_SCENARIO(coordination_full_attendance, "coordination",
                "Ana is free 09:00-11:00, Bo 10:00-12:00; a 60-minute meeting with both required, on a "
                "30-minute grid.",
                "The chosen slot is the first time both are free (10:00) and both attend; no candidate "
                "starts before every required participant is available.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    const auto ana = makeParticipant("ana", "Ana");
                    const auto bo = makeParticipant("bo", "Bo");
                    addParticipant(world, ana);
                    addParticipant(world, bo);
                    markAvailable(world, ana.id, span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 11)));
                    markAvailable(world, bo.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 12)));

                    coordination::MeetingRequest request =
                        meetingRequest(span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18)));
                    request.required.push_back({ana.id, {}});
                    request.required.push_back({bo.id, {}});
                    const auto plan = coordination::optimizeMeeting(request, world, utcZone());
                    EXPECT_EQ(plan.status, core::SolverStatus::FeasibleHeuristic);
                    EXPECT_FALSE(plan.alternatives.empty());
                    if (!plan.alternatives.empty()) {
                        EXPECT_EQ(plan.alternatives.front().interval.begin(), utc(2026, 3, 2, 10));
                        EXPECT_EQ(plan.alternatives.front().attending.size(), std::size_t{2});
                    }
                })

CORPUS_SCENARIO(coordination_quorum, "coordination",
                "Three required participants; Ana and Bo are free 10:00-11:00, Clara is unavailable all day; "
                "quorum mode with a minimum of 2.",
                "A meeting is found with exactly 2 attendees and the reason states the quorum 2/3; the "
                "unavailable participant is never counted.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    const auto ana = makeParticipant("ana", "Ana");
                    const auto bo = makeParticipant("bo", "Bo");
                    const auto clara = makeParticipant("clara", "Clara");
                    addParticipant(world, ana);
                    addParticipant(world, bo);
                    addParticipant(world, clara);
                    markAvailable(world, ana.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)));
                    markAvailable(world, bo.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)));
                    markState(world, clara.id, span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17)),
                              coordination::AvailabilityState::Unavailable);

                    coordination::MeetingRequest request =
                        meetingRequest(span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18)));
                    request.required.push_back({ana.id, {}});
                    request.required.push_back({bo.id, {}});
                    request.required.push_back({clara.id, {}});
                    request.mode = coordination::SchedulingMode::Quorum;
                    request.minimumQuorum = 2;

                    const auto plan = coordination::optimizeMeeting(request, world, utcZone());
                    EXPECT_EQ(plan.status, core::SolverStatus::FeasibleHeuristic);
                    EXPECT_FALSE(plan.alternatives.empty());
                    if (!plan.alternatives.empty()) {
                        EXPECT_EQ(plan.alternatives.front().attending.size(), std::size_t{2});
                        EXPECT_TRUE(candidateHasReason(plan.alternatives.front(), "quorum 2/3"));
                    }
                })

CORPUS_SCENARIO(coordination_incompatible_time_zones, "coordination",
                "Ana (Europe/Berlin) and Bo (Asia/Tokyo) are each available 09:00-17:00 local on 2026-03-02; "
                "the search window is the whole UTC day.",
                "No false overlap is invented: the plan reports NoFeasibleWithinLimit with no alternatives and "
                "names the time zones involved.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    const auto ana = makeParticipant("ana", "Ana", "Europe/Berlin");
                    const auto bo = makeParticipant("bo", "Bo", "Asia/Tokyo");
                    addParticipant(world, ana);
                    addParticipant(world, bo);

                    const core::FixedOffsetZoneConverter berlin(std::chrono::minutes{60});
                    const core::FixedOffsetZoneConverter tokyo(std::chrono::minutes{9 * 60});
                    const core::LocalDate day{2026, 3, 2};
                    addSubmission(world, submission(
                                             "ana-availability", ana.id,
                                             {availabilityEntry(localSpan(day, core::LocalTime{9, 0, 0},
                                                                          core::LocalTime{17, 0, 0}, berlin,
                                                                          "Europe/Berlin"),
                                                                 coordination::AvailabilityState::Available)},
                                             "Europe/Berlin"));
                    addSubmission(world, submission(
                                             "bo-availability", bo.id,
                                             {availabilityEntry(localSpan(day, core::LocalTime{9, 0, 0},
                                                                          core::LocalTime{17, 0, 0}, tokyo,
                                                                          "Asia/Tokyo"),
                                                                 coordination::AvailabilityState::Available)},
                                             "Asia/Tokyo"));

                    coordination::MeetingRequest request =
                        meetingRequest(core::Interval(utc(2026, 3, 1), utc(2026, 3, 3)));
                    request.required.push_back({ana.id, {}});
                    request.required.push_back({bo.id, {}});
                    const auto plan = coordination::optimizeMeeting(request, world, berlin);
                    EXPECT_EQ(plan.status, core::SolverStatus::NoFeasibleWithinLimit);
                    EXPECT_TRUE(plan.alternatives.empty());
                    EXPECT_TRUE(plan.explanation.find("Time zones involved") != std::string::npos);
                    EXPECT_TRUE(plan.explanation.find("Asia/Tokyo") != std::string::npos);
                })

CORPUS_SCENARIO(coordination_negotiable_commitment, "coordination",
                "Ana has a negotiable chess-club commitment Monday 10:00-11:00 and is otherwise free; the "
                "meeting must be exactly then.",
                "Strict mode finds nothing; negotiation-aware mode offers the slot only as needing negotiation "
                "with an approval-requiring suggestion, and the commitment is not moved or approved.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    auto ana = makeParticipant("ana", "Ana");
                    coordination::RecurringCommitment commitment;
                    commitment.id = "club";
                    commitment.description = "chess club";
                    commitment.window = coordination::WeeklyAvailabilityWindow{1, core::LocalTime{10, 0, 0},
                                                                              core::LocalTime{11, 0, 0}};
                    commitment.negotiable = true;
                    commitment.approvedToMove = false;
                    ana.commitments.push_back(commitment);
                    addParticipant(world, ana);
                    markAvailable(world, ana.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)));

                    coordination::MeetingRequest request =
                        meetingRequest(span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)));
                    request.required.push_back({ana.id, {}});

                    const auto strict = coordination::optimizeMeeting(request, world, utcZone());
                    EXPECT_EQ(strict.status, core::SolverStatus::NoFeasibleWithinLimit);

                    request.mode = coordination::SchedulingMode::NegotiationAware;
                    const auto negotiated = coordination::optimizeMeeting(request, world, utcZone());
                    EXPECT_EQ(negotiated.status, core::SolverStatus::FeasibleHeuristic);
                    EXPECT_FALSE(negotiated.alternatives.empty());
                    if (!negotiated.alternatives.empty()) {
                        EXPECT_TRUE(negotiated.alternatives.front().needsNegotiation);
                        EXPECT_FALSE(negotiated.alternatives.front().negotiationSuggestions.empty());
                        if (!negotiated.alternatives.front().negotiationSuggestions.empty()) {
                            EXPECT_TRUE(
                                negotiated.alternatives.front().negotiationSuggestions.front().requiresApproval);
                        }
                    }
                    EXPECT_EQ(world.participants.front().commitments.size(), std::size_t{1});
                    EXPECT_FALSE(world.participants.front().commitments.front().approvedToMove);
                })

CORPUS_SCENARIO(coordination_unknown_availability, "coordination",
                "Ana's whole day is marked Unknown.",
                "Unknown is never treated as free: no alternative is produced and the state is not scheduling "
                "usable.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    const auto ana = makeParticipant("ana", "Ana");
                    addParticipant(world, ana);
                    markState(world, ana.id, span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17)),
                              coordination::AvailabilityState::Unknown);

                    coordination::MeetingRequest request =
                        meetingRequest(span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17)));
                    request.required.push_back({ana.id, {}});
                    const auto plan = coordination::optimizeMeeting(request, world, utcZone());
                    EXPECT_EQ(plan.status, core::SolverStatus::NoFeasibleWithinLimit);
                    EXPECT_TRUE(plan.alternatives.empty());
                    EXPECT_FALSE(coordination::isSchedulingUsable(coordination::AvailabilityState::Unknown));
                })

CORPUS_SCENARIO(coordination_recurring_unequal_inconvenience, "coordination",
                "Ana already carries a burden of 10; two candidate slots: X inconveniences Bo (Ana +1), Y "
                "inconveniences Ana (+4).",
                "Min-max and min-sum rank the same options differently; the reported maximum burden equals an "
                "independent max over history + delta.",
                "X: max 11, total 16; Y: max 14, total 15", {
                    const auto ana = coordination::participantId("ana");
                    const auto bo = coordination::participantId("bo");
                    std::map<coordination::ParticipantId, double> history;
                    history[ana] = 10.0;
                    history[bo] = 0.0;

                    const std::vector<coordination::FairnessOption> options{
                        coordination::FairnessOption{"X", "small maximum", {{ana, 1.0}, {bo, 5.0}}},
                        coordination::FairnessOption{"Y", "small total", {{ana, 4.0}, {bo, 1.0}}},
                    };

                    const auto minMax =
                        coordination::chooseFairnessOption(options, history, coordination::FairnessObjective::MinMax);
                    const auto minSum =
                        coordination::chooseFairnessOption(options, history, coordination::FairnessObjective::MinSum);
                    EXPECT_TRUE(minMax.has_value());
                    EXPECT_TRUE(minSum.has_value());
                    if (minMax) {
                        EXPECT_EQ(minMax->optionId, std::string("X"));
                        EXPECT_NEAR(minMax->maximumBurden, 11.0, 1e-12);
                    }
                    if (minSum) {
                        EXPECT_EQ(minSum->optionId, std::string("Y"));
                        EXPECT_NEAR(minSum->totalBurden, 15.0, 1e-12);
                    }

                    // Independent reference for the min-max value of option X.
                    double reference = 0.0;
                    for (const auto& [participant, delta] : options[0].burdenDelta) {
                        reference = std::max(reference, coordination::burdenFor(history, participant) + delta);
                    }
                    EXPECT_NEAR(reference, 11.0, 1e-12);
                })

CORPUS_SCENARIO(coordination_tutor_matching, "coordination",
                "One student (Sam) needs math; Tina is free 10:00-12:00 and Tom 11:00-12:00, both teach math.",
                "The student is matched with the tutor whose availability starts earlier (Tina at 10:00), the "
                "reason mentions the subject match, and alternatives are reported.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    const auto student = makeParticipant("s1", "Sam");
                    const auto tina = makeParticipant("t1", "Tina");
                    const auto tom = makeParticipant("t2", "Tom");
                    addParticipant(world, student);
                    addParticipant(world, tina);
                    addParticipant(world, tom);
                    markAvailable(world, student.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 12)));
                    markAvailable(world, tina.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 12)));
                    markAvailable(world, tom.id, span(utc(2026, 3, 2, 11), utc(2026, 3, 2, 12)));

                    coordination::TutoringRequest request;
                    request.planningWindow = span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 14));
                    request.students.push_back(studentRequest(student.id, "math"));
                    request.tutors.push_back(tutorProfile(tina.id, {"math"}, 2));
                    request.tutors.push_back(tutorProfile(tom.id, {"math"}, 2));

                    const auto plan =
                        coordination::allocateTutoring(request, world, coordination::TutoringHistory{}, utcZone());
                    EXPECT_EQ(plan.status, core::SolverStatus::FeasibleHeuristic);
                    EXPECT_EQ(plan.assignments.size(), std::size_t{1});
                    if (!plan.assignments.empty()) {
                        EXPECT_EQ(plan.assignments.front().tutor, tina.id);
                        EXPECT_TRUE(hasReason(plan.assignments.front().reasons, "subject"));
                        EXPECT_FALSE(plan.assignments.front().alternatives.empty());
                    }
                })

CORPUS_SCENARIO(coordination_one_slot_tutor, "coordination",
                "Two students need math at the same 10:00-11:00 slot; the only tutor can take one session.",
                "Exactly one student is assigned and the other is explained (workload), never dropped "
                "silently.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    const auto first = makeParticipant("s1", "Sam");
                    const auto second = makeParticipant("s2", "Sara");
                    const auto tutor = makeParticipant("t1", "Tina");
                    addParticipant(world, first);
                    addParticipant(world, second);
                    addParticipant(world, tutor);
                    markAvailable(world, first.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)));
                    markAvailable(world, second.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)));
                    markAvailable(world, tutor.id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)));

                    coordination::TutoringRequest request;
                    request.planningWindow = span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 14));
                    request.students.push_back(studentRequest(first.id, "math"));
                    request.students.push_back(studentRequest(second.id, "math"));
                    request.tutors.push_back(tutorProfile(tutor.id, {"math"}, 1));

                    const auto plan =
                        coordination::allocateTutoring(request, world, coordination::TutoringHistory{}, utcZone());
                    EXPECT_EQ(plan.assignments.size(), std::size_t{1});
                    EXPECT_EQ(plan.unassignedExplanations.size(), std::size_t{1});
                    if (!plan.unassignedExplanations.empty()) {
                        EXPECT_TRUE(plan.unassignedExplanations.front().find("workload") != std::string::npos);
                    }
                })

CORPUS_SCENARIO(coordination_last_minute_cancellation, "coordination",
                "A 16:00-17:00 tutoring session with three required participants; Clara cancels at the last "
                "minute, Bo is only free until 16:30, shorter sessions are permitted, minimum 2 participants.",
                "The decision is ProceedShorter with 16:00-16:30, which lies inside the original interval and "
                "is no longer than it; freed intervals are offered to the personal scheduler.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    const auto ana = makeParticipant("ana", "Ana");
                    const auto bo = makeParticipant("bo", "Bo");
                    const auto clara = makeParticipant("clara", "Clara");
                    addParticipant(world, ana);
                    addParticipant(world, bo);
                    addParticipant(world, clara);
                    markAvailable(world, ana.id, span(utc(2026, 3, 2, 16), utc(2026, 3, 2, 17)));
                    markAvailable(world, bo.id, span(utc(2026, 3, 2, 16), utc(2026, 3, 2, 16, 30)));
                    markState(world, clara.id, span(utc(2026, 3, 2, 16), utc(2026, 3, 2, 17)),
                              coordination::AvailabilityState::Unavailable);

                    coordination::CancellationInput input;
                    input.event.eventId = "session-1";
                    input.event.kind = coordination::CoordinationEventKind::Tutoring;
                    input.event.interval = span(utc(2026, 3, 2, 16), utc(2026, 3, 2, 17));
                    input.event.requiredParticipants = {ana.id, bo.id, clara.id};
                    input.event.canceledParticipants = {clara.id};
                    input.event.minimumParticipants = 2;
                    input.policy.shorterSessionPermitted = true;

                    const auto result = coordination::reconcileCancellation(input, world, utcZone());
                    EXPECT_EQ(result.decision, coordination::CancellationDecision::ProceedShorter);
                    EXPECT_TRUE(result.proposedInterval.has_value());
                    if (result.proposedInterval) {
                        EXPECT_EQ(result.proposedInterval->begin(), utc(2026, 3, 2, 16));
                        EXPECT_EQ(result.proposedInterval->end(), utc(2026, 3, 2, 16, 30));
                        EXPECT_TRUE(input.event.interval.begin() <= result.proposedInterval->begin());
                        EXPECT_TRUE(result.proposedInterval->end() <= input.event.interval.end());
                    }
                    EXPECT_FALSE(result.freedOffers.empty());

                    RecordingScheduler scheduler;
                    coordination::publishToPersonalScheduler(result, scheduler);
                    EXPECT_EQ(scheduler.offers.size(), result.freedOffers.size());
                })

CORPUS_SCENARIO(coordination_room_conflict, "coordination",
                "Two bookings of the same room, first overlapping and then disjoint.",
                "Only the overlapping bookings are reported as a conflict, and the explanation names both "
                "purposes.",
                std::nullopt, {
                    const coordination::RoomId id = coordination::roomId("r1");
                    const std::vector<coordination::ResourceBooking> overlapping{
                        coordination::ResourceBooking{id, span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), "lecture"},
                        coordination::ResourceBooking{id, span(utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10, 30)),
                                                      "tutorial"},
                    };
                    const auto conflicts = coordination::detectRoomConflicts(overlapping);
                    EXPECT_EQ(conflicts.size(), std::size_t{1});
                    if (!conflicts.empty()) {
                        EXPECT_EQ(conflicts.front().room, id);
                        EXPECT_TRUE(conflicts.front().explanation.find("lecture") != std::string::npos);
                        EXPECT_TRUE(conflicts.front().explanation.find("tutorial") != std::string::npos);
                    }

                    const std::vector<coordination::ResourceBooking> disjoint{
                        coordination::ResourceBooking{id, span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), "lecture"},
                        coordination::ResourceBooking{id, span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)), "tutorial"},
                    };
                    EXPECT_TRUE(coordination::detectRoomConflicts(disjoint).empty());
                })

CORPUS_SCENARIO(coordination_group_min_max, "coordination",
                "Seven members, club rules min 3 / preferred 4 / max 5, no leader required, shared "
                "availability not required.",
                "Every group is within [min, max] and every member is either assigned or explicitly listed as "
                "unassigned.",
                std::nullopt, {
                    coordination::ClubRules rules;
                    rules.minSize = 3;
                    rules.preferredSize = 4;
                    rules.maxSize = 5;
                    rules.leaderRequired = false;
                    rules.requireSharedAvailability = false;

                    std::vector<coordination::ClubMemberProfile> members;
                    for (int i = 0; i < 7; ++i) {
                        members.push_back(member("m" + std::to_string(i)));
                    }
                    coordination::CoordinationWorld world;
                    const auto allocation = coordination::allocateClubGroups(
                        rules, members, {}, world, span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 19)), utcZone());
                    EXPECT_EQ(allocation.groups.size(), std::size_t{2});
                    std::size_t assigned = 0;
                    for (const auto& group : allocation.groups) {
                        EXPECT_TRUE(static_cast<int>(group.members.size()) >= rules.minSize);
                        EXPECT_TRUE(static_cast<int>(group.members.size()) <= rules.maxSize);
                        assigned += group.members.size();
                    }
                    EXPECT_EQ(assigned + allocation.unassigned.size(), members.size());
                })

CORPUS_SCENARIO(coordination_leader_requirement, "coordination",
                "Three members where only m0 has the required leader skill, then the same three with no "
                "leader-capable member.",
                "A group is formed with m0 as leader when possible; without a leader-capable member no group is "
                "formed, everybody is unassigned and the warning names the leader requirement.",
                std::nullopt, {
                    coordination::ClubRules rules;
                    rules.minSize = 2;
                    rules.preferredSize = 3;
                    rules.maxSize = 4;
                    rules.leaderRequired = true;
                    rules.leaderSkills = {"lead"};
                    rules.requireSharedAvailability = false;

                    coordination::CoordinationWorld world;
                    const auto allocation =
                        coordination::allocateClubGroups(rules,
                                                          {member("m0", {"lead"}), member("m1"), member("m2")},
                                                          {}, world,
                                                          span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 19)), utcZone());
                    EXPECT_EQ(allocation.groups.size(), std::size_t{1});
                    if (!allocation.groups.empty()) {
                        EXPECT_TRUE(allocation.groups.front().leader.has_value());
                        if (allocation.groups.front().leader) {
                            EXPECT_EQ(allocation.groups.front().leader->value(), std::string("m0"));
                        }
                    }

                    const auto impossible =
                        coordination::allocateClubGroups(rules, {member("n0"), member("n1"), member("n2")}, {},
                                                          world,
                                                          span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 19)), utcZone());
                    EXPECT_TRUE(impossible.groups.empty());
                    EXPECT_EQ(impossible.unassigned.size(), std::size_t{3});
                    EXPECT_FALSE(impossible.warnings.empty());
                    if (!impossible.warnings.empty()) {
                        EXPECT_TRUE(impossible.warnings.front().find("leader") != std::string::npos);
                    }
                })
