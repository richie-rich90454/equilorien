#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/Reconciliation.h"

#include <optional>
#include <string>
#include <vector>

using namespace equilorien::coordination;
using namespace equilorien::coordination::test;

namespace {

class RecordingScheduler final : public PersonalSchedulerPort {
public:
    void offerFreedIntervals(const std::vector<FreedIntervalOffer>& value) override
    {
        offers.insert(offers.end(), value.begin(), value.end());
    }
    void proposeReschedule(const std::string& sourceEventId, const Interval& interval) override
    {
        rescheduledEvent = sourceEventId;
        rescheduled = interval;
    }

    std::vector<FreedIntervalOffer> offers;
    std::optional<Interval> rescheduled;
    std::string rescheduledEvent;
};

} // namespace

TEST(cancellation_shortens_a_session_when_the_tail_is_not_free)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    const auto bo = makeParticipant("bo", "Bo");
    const auto clara = makeParticipant("clara", "Clara");
    addParticipant(world, ana);
    addParticipant(world, bo);
    addParticipant(world, clara);
    markAvailable(world, ana.id, span(2026, 3, 2, 16, 0, 60));
    markAvailable(world, bo.id, span(2026, 3, 2, 16, 0, 30));
    markState(world, clara.id, span(2026, 3, 2, 16, 0, 60), AvailabilityState::Unavailable);

    CancellationInput input;
    input.event.eventId = "session-1";
    input.event.kind = CoordinationEventKind::Tutoring;
    input.event.interval = span(2026, 3, 2, 16, 0, 60);
    input.event.requiredParticipants = {ana.id, bo.id, clara.id};
    input.event.canceledParticipants = {clara.id};
    input.event.minimumParticipants = 2;
    input.policy.shorterSessionPermitted = true;

    const auto result = reconcileCancellation(input, world, utcZone());
    EXPECT_EQ(result.decision, CancellationDecision::ProceedShorter);
    EXPECT_TRUE(result.proposedInterval.has_value());
    if (result.proposedInterval) {
        EXPECT_EQ(result.proposedInterval->begin(), utc(2026, 3, 2, 16, 0));
        EXPECT_EQ(result.proposedInterval->end(), utc(2026, 3, 2, 16, 30));
    }
    EXPECT_FALSE(result.freedOffers.empty());
}

TEST(cancellation_uses_a_substitute_with_the_required_skill)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    const auto bo = makeParticipant("bo", "Bo");
    auto clara = makeParticipant("clara", "Clara");
    clara.skills = {"math"};
    addParticipant(world, ana);
    addParticipant(world, bo);
    addParticipant(world, clara);
    markAvailable(world, ana.id, span(2026, 3, 2, 16, 0, 60));
    markState(world, bo.id, span(2026, 3, 2, 16, 0, 60), AvailabilityState::Unavailable);
    markAvailable(world, clara.id, span(2026, 3, 2, 16, 0, 60));

    CancellationInput input;
    input.event.eventId = "tutoring-1";
    input.event.interval = span(2026, 3, 2, 16, 0, 60);
    input.event.requiredParticipants = {ana.id, bo.id};
    input.event.canceledParticipants = {bo.id};
    input.event.minimumParticipants = 2;
    input.event.substituteSkills = {"math"};
    input.substituteCandidates = {clara.id};
    input.policy.shorterSessionPermitted = false;

    const auto result = reconcileCancellation(input, world, utcZone());
    EXPECT_EQ(result.decision, CancellationDecision::ProceedWithSubstitute);
    EXPECT_TRUE(result.substitute.has_value());
    if (result.substitute) {
        EXPECT_EQ(result.substitute->value(), std::string("clara"));
    }
}

TEST(cancellation_reschedule_offers_the_old_interval_to_the_personal_scheduler)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    const auto bo = makeParticipant("bo", "Bo");
    addParticipant(world, ana);
    addParticipant(world, bo);
    markAvailable(world, ana.id, span(2026, 3, 2, 18, 0, 60));
    markState(world, bo.id, span(2026, 3, 2, 16, 0, 60), AvailabilityState::Unavailable);

    CancellationInput input;
    input.event.eventId = "meeting-1";
    input.event.interval = span(2026, 3, 2, 16, 0, 60);
    input.event.requiredParticipants = {ana.id, bo.id};
    input.event.canceledParticipants = {bo.id};
    input.event.minimumParticipants = 1;
    input.policy.shorterSessionPermitted = false;
    input.policy.allowSubstitute = false;
    input.rescheduleWindow = span(2026, 3, 2, 18, 0, 60);

    const auto result = reconcileCancellation(input, world, utcZone());
    EXPECT_EQ(result.decision, CancellationDecision::Reschedule);
    EXPECT_TRUE(result.proposedInterval.has_value());
    if (result.proposedInterval) {
        EXPECT_EQ(result.proposedInterval->begin(), utc(2026, 3, 2, 18, 0));
        EXPECT_EQ(result.proposedInterval->end(), utc(2026, 3, 2, 19, 0));
    }
    EXPECT_EQ(result.freedOffers.size(), 2u);

    RecordingScheduler scheduler;
    publishToPersonalScheduler(result, scheduler);
    EXPECT_EQ(scheduler.offers.size(), 2u);
    EXPECT_TRUE(scheduler.rescheduled.has_value());
    EXPECT_EQ(scheduler.rescheduledEvent, std::string("meeting-1"));
    if (scheduler.rescheduled) {
        EXPECT_EQ(scheduler.rescheduled->begin(), utc(2026, 3, 2, 18, 0));
    }
}

TEST(cancellation_that_cannot_proceed_still_returns_the_freed_interval)
{
    CoordinationWorld world;
    const auto ana = makeParticipant("ana", "Ana");
    const auto bo = makeParticipant("bo", "Bo");
    addParticipant(world, ana);
    addParticipant(world, bo);
    markAvailable(world, ana.id, span(2026, 3, 2, 20, 0, 60));
    markState(world, bo.id, span(2026, 3, 2, 16, 0, 60), AvailabilityState::Unavailable);

    CancellationInput input;
    input.event.eventId = "meeting-2";
    input.event.interval = span(2026, 3, 2, 16, 0, 60);
    input.event.requiredParticipants = {ana.id, bo.id};
    input.event.canceledParticipants = {bo.id};
    input.event.minimumParticipants = 2;
    input.policy.shorterSessionPermitted = true;
    input.policy.allowSubstitute = false;

    const auto result = reconcileCancellation(input, world, utcZone());
    EXPECT_EQ(result.decision, CancellationDecision::CannotProceed);
    EXPECT_EQ(result.freedOffers.size(), 2u);

    RecordingScheduler scheduler;
    publishToPersonalScheduler(result, scheduler);
    EXPECT_EQ(scheduler.offers.size(), 2u);
    EXPECT_FALSE(scheduler.rescheduled.has_value());
}
