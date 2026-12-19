#include "Coordination/Reconciliation.h"

#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

namespace equilorien::coordination {

const char* toString(CoordinationEventKind kind)
{
    return kind == CoordinationEventKind::Tutoring ? "tutoring" : "meeting";
}

const char* toString(CancellationDecision decision)
{
    switch (decision) {
    case CancellationDecision::Proceed: return "proceed";
    case CancellationDecision::ProceedWithSubstitute: return "proceed with substitute";
    case CancellationDecision::ProceedShorter: return "proceed shorter";
    case CancellationDecision::Reschedule: return "reschedule";
    case CancellationDecision::CannotProceed: return "cannot proceed";
    }
    return "cannot proceed";
}

namespace {

bool containsId(const std::vector<ParticipantId>& ids, const ParticipantId& id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

std::vector<ParticipantId> without(const std::vector<ParticipantId>& ids, const std::vector<ParticipantId>& removed)
{
    std::vector<ParticipantId> result;
    for (const auto& id : ids) {
        if (!containsId(removed, id) && !containsId(result, id)) {
            result.push_back(id);
        }
    }
    return result;
}

bool allAvailable(const CoordinationWorld& world, const std::vector<ParticipantId>& ids, const Interval& interval,
                  const TimeZoneConverter& converter)
{
    return std::all_of(ids.begin(), ids.end(), [&](const ParticipantId& id) {
        return isSchedulingUsable(world.availabilityOf(id, interval, converter));
    });
}

bool hasRequiredSkills(const CoordinationWorld& world, const ParticipantId& id,
                       const std::vector<std::string>& skills)
{
    const Participant* participant = world.findParticipant(id);
    if (participant == nullptr) {
        return false;
    }
    return std::all_of(skills.begin(), skills.end(),
                       [&](const std::string& skill) { return hasSkill(*participant, skill); });
}

std::vector<Interval> leftoverPieces(const Interval& original, const Interval& kept)
{
    return original.subtract(kept);
}

struct RescheduleOption {
    Interval interval;
    Duration duration;
};

std::optional<Interval> findShorter(const CanceledCoordinationEvent& event, const std::vector<ParticipantId>& remaining,
                                    const CancellationPolicy& policy, const CoordinationWorld& world,
                                    const TimeZoneConverter& converter, std::chrono::minutes granularity)
{
    if (!policy.shorterSessionPermitted || remaining.empty()) {
        return std::nullopt;
    }
    const std::int64_t total = event.interval.duration().seconds();
    const std::int64_t minimum = policy.minimumUsefulDuration.seconds();
    const std::int64_t step = std::max<std::int64_t>(60, std::chrono::duration_cast<std::chrono::seconds>(granularity).count());
    if (total <= minimum) {
        return std::nullopt;
    }
    for (std::int64_t length = total - step; length >= minimum; length -= step) {
        for (Instant start = event.interval.begin(); start + std::chrono::seconds(length) <= event.interval.end();
             start += std::chrono::seconds(step)) {
            const Interval candidate(start, start + std::chrono::seconds(length));
            if (allAvailable(world, remaining, candidate, converter)) {
                return candidate;
            }
        }
    }
    return std::nullopt;
}

std::optional<RescheduleOption> findReschedule(const CancellationInput& input,
                                               const std::vector<ParticipantId>& participants,
                                               const CoordinationWorld& world,
                                               const TimeZoneConverter& converter)
{
    if (participants.empty() || !isValidInterval(input.rescheduleWindow)) {
        return std::nullopt;
    }
    const std::int64_t minimum = input.policy.minimumUsefulDuration.seconds();
    const std::int64_t original = input.event.interval.duration().seconds();
    const std::int64_t step = std::max<std::int64_t>(60, std::chrono::duration_cast<std::chrono::seconds>(input.granularity).count());
    for (std::int64_t length = std::max(original, minimum); length >= minimum; length -= step) {
        const Duration duration = Duration::fromSeconds(length);
        for (const Instant& start : gridStarts(input.rescheduleWindow, duration, input.granularity)) {
            const Interval candidate(start, start + std::chrono::seconds(length));
            if (!covers(input.rescheduleWindow, candidate)) {
                continue;
            }
            if (allAvailable(world, participants, candidate, converter)) {
                return RescheduleOption{candidate, duration};
            }
        }
    }
    return std::nullopt;
}

} // namespace

CancellationReconciliation reconcileCancellation(const CancellationInput& input, const CoordinationWorld& world,
                                                 const TimeZoneConverter& converter)
{
    CancellationReconciliation result;
    const auto& event = input.event;
    result.sourceEventId = event.eventId;
    if (!isValidInterval(event.interval)) {
        result.decision = CancellationDecision::CannotProceed;
        result.reasons.push_back("the event interval is invalid");
        return result;
    }

    const bool wholeCanceled = event.canceledParticipants.empty();
    const std::vector<ParticipantId> remaining = without(event.requiredParticipants, event.canceledParticipants);

    auto offerWholeFor = [&](const std::vector<ParticipantId>& people, const std::string& reason) {
        for (const auto& id : people) {
            result.freedOffers.push_back(FreedIntervalOffer{event.interval, event.eventId, reason, {id}});
        }
    };

    if (!wholeCanceled) {
        result.reasons.push_back("canceled: "
                                 + std::to_string(event.canceledParticipants.size()) + " participant(s)");
        if (static_cast<int>(remaining.size()) >= event.minimumParticipants
            && allAvailable(world, remaining, event.interval, converter)) {
            result.decision = CancellationDecision::Proceed;
            result.proposedInterval = event.interval;
            result.proposedDuration = event.interval.duration();
            result.reasons.push_back("the remaining participants can still attend");
            offerWholeFor(event.canceledParticipants, "canceled participant no longer needs the interval");
            return result;
        }

        if (input.policy.allowSubstitute) {
            for (const auto& candidate : input.substituteCandidates) {
                if (containsId(event.requiredParticipants, candidate) || containsId(event.canceledParticipants, candidate)) {
                    continue;
                }
                if (!hasRequiredSkills(world, candidate, event.substituteSkills)) {
                    continue;
                }
                std::vector<ParticipantId> attendees = remaining;
                attendees.push_back(candidate);
                if (static_cast<int>(attendees.size()) >= event.minimumParticipants
                    && allAvailable(world, attendees, event.interval, converter)) {
                    result.decision = CancellationDecision::ProceedWithSubstitute;
                    result.substitute = candidate;
                    result.proposedInterval = event.interval;
                    result.proposedDuration = event.interval.duration();
                    result.reasons.push_back("substitute " + candidate.value()
                                             + " is available for the whole interval");
                    offerWholeFor(event.canceledParticipants, "canceled participant no longer needs the interval");
                    return result;
                }
            }
            result.reasons.push_back("no available substitute with the required skills");
        }
    } else {
        result.reasons.push_back("the whole event was canceled");
    }

    std::optional<Interval> shorter;
    if (!wholeCanceled && static_cast<int>(remaining.size()) >= event.minimumParticipants) {
        shorter = findShorter(event, remaining, input.policy, world, converter, input.granularity);
    }
    const std::vector<ParticipantId> rescheduleParticipants = remaining.empty() ? event.requiredParticipants : remaining;
    const auto rescheduled = findReschedule(input, rescheduleParticipants, world, converter);

    auto applyShorter = [&](const Interval& kept) {
        result.decision = CancellationDecision::ProceedShorter;
        result.proposedInterval = kept;
        result.proposedDuration = kept.duration();
        result.reasons.push_back("shortened to "
                                 + std::to_string(static_cast<int>(kept.duration().minutes()))
                                 + " minutes, at least the minimum useful duration");
        offerWholeFor(event.canceledParticipants, "canceled participant no longer needs the interval");
        for (const auto& id : remaining) {
            for (const auto& piece : leftoverPieces(event.interval, kept)) {
                result.freedOffers.push_back(
                    FreedIntervalOffer{piece, event.eventId, "freed by shortening the session", {id}});
            }
        }
    };

    auto applyReschedule = [&](const RescheduleOption& option) {
        result.decision = CancellationDecision::Reschedule;
        result.proposedInterval = option.interval;
        result.proposedDuration = option.duration;
        result.reasons.push_back("rescheduled to a new interval inside the requested window");
        offerWholeFor(event.requiredParticipants, "the event moved, so the old interval is free");
    };

    if (wholeCanceled) {
        if (rescheduled) {
            applyReschedule(*rescheduled);
        } else {
            result.decision = CancellationDecision::CannotProceed;
            result.reasons.push_back("no new interval was found for a reschedule");
            offerWholeFor(event.requiredParticipants, "event canceled");
        }
        return result;
    }

    if (input.policy.preferRescheduleOverShorter) {
        if (rescheduled) {
            applyReschedule(*rescheduled);
        } else if (shorter) {
            applyShorter(*shorter);
        }
    } else {
        if (shorter) {
            applyShorter(*shorter);
        } else if (rescheduled) {
            applyReschedule(*rescheduled);
        }
    }

    if (result.decision == CancellationDecision::CannotProceed) {
        result.reasons.push_back("no shorter session and no reschedule slot were feasible");
        offerWholeFor(event.requiredParticipants, "event cannot proceed");
    }
    return result;
}

void publishToPersonalScheduler(const CancellationReconciliation& reconciliation, PersonalSchedulerPort& port)
{
    if (!reconciliation.freedOffers.empty()) {
        port.offerFreedIntervals(reconciliation.freedOffers);
    }
    if (reconciliation.decision == CancellationDecision::Reschedule && reconciliation.proposedInterval) {
        port.proposeReschedule(reconciliation.sourceEventId, *reconciliation.proposedInterval);
    }
}

} // namespace equilorien::coordination
