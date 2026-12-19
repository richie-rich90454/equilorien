#include "Coordination/World.h"

#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <cstdint>

namespace equilorien::coordination {

namespace {

bool isUsableLike(AvailabilityState state)
{
    return state == AvailabilityState::Available || state == AvailabilityState::Preferred
           || state == AvailabilityState::Inconvenient || state == AvailabilityState::Negotiable;
}

} // namespace

const Participant* CoordinationWorld::findParticipant(const ParticipantId& id) const
{
    const auto it = std::find_if(participants.begin(), participants.end(),
                                 [&](const Participant& participant) { return participant.id == id; });
    return it == participants.end() ? nullptr : &*it;
}

std::vector<const AvailabilitySubmission*> CoordinationWorld::submissionsFor(const ParticipantId& id) const
{
    std::vector<const AvailabilitySubmission*> result;
    for (const auto& submission : submissions) {
        if (submission.participant == id) {
            result.push_back(&submission);
        }
    }
    return result;
}

std::vector<CommitmentHit> commitmentsOverlapping(const Participant& participant, Interval interval,
                                                  const TimeZoneConverter& converter)
{
    std::vector<CommitmentHit> hits;

    for (const auto& commitment : participant.negotiableCommitments) {
        if (commitment.interval.overlaps(interval)) {
            hits.push_back(CommitmentHit{commitment.id, commitment.interval, commitment.description,
                                         true, commitment.approvedToMove});
        }
    }

    if (!isValidInterval(interval) || participant.commitments.empty()) {
        return hits;
    }

    const LocalDate firstDate = dateAt(interval.begin(), converter, participant.timeZoneId).addDays(-1);
    const LocalDate lastDate = dateAt(interval.end(), converter, participant.timeZoneId).addDays(1);
    constexpr std::int64_t kMaxDays = 400;
    const std::int64_t span = std::min<std::int64_t>(lastDate.toEpochDays() - firstDate.toEpochDays(), kMaxDays);

    for (std::int64_t offset = 0; offset <= span; ++offset) {
        const LocalDate date = firstDate.addDays(offset);
        for (const auto& commitment : participant.commitments) {
            if (commitment.window.weekday != date.isoWeekday() || commitment.until < date) {
                continue;
            }
            const Interval occurrence(instantAt(date, commitment.window.begin, converter, participant.timeZoneId),
                                      instantAt(date, commitment.window.end, converter, participant.timeZoneId));
            if (!isValidInterval(occurrence) || !occurrence.overlaps(interval)) {
                continue;
            }
            hits.push_back(CommitmentHit{commitment.id, occurrence, commitment.description,
                                         commitment.negotiable, commitment.approvedToMove});
        }
    }
    return hits;
}

AvailabilityState CoordinationWorld::availabilityOf(const ParticipantId& id, Interval interval,
                                                     const TimeZoneConverter& converter) const
{
    const Participant* participant = findParticipant(id);
    if (participant == nullptr || !participant->active) {
        return AvailabilityState::Unavailable;
    }

    std::vector<AvailabilitySubmission> own;
    for (const auto& submission : submissions) {
        if (submission.participant == id) {
            own.push_back(submission);
        }
    }
    AvailabilityState state = stateAt(own, interval, converter);

    for (const auto& period : participant->unavailablePeriods) {
        if (period.overlaps(interval)) {
            state = combineAvailability(state, AvailabilityState::Unavailable);
        }
    }

    for (const auto& hit : commitmentsOverlapping(*participant, interval, converter)) {
        if (hit.approvedToMove) {
            continue;
        }
        state = combineAvailability(state, hit.negotiable ? AvailabilityState::Negotiable
                                                         : AvailabilityState::Unavailable);
    }

    if (participant->availabilityConfirmation != AvailabilityConfirmation::Confirmed && isUsableLike(state)) {
        state = AvailabilityState::Unconfirmed;
    }
    return state;
}

} // namespace equilorien::coordination
