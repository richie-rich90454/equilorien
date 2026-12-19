#pragma once

#include "Coordination/Availability.h"
#include "Coordination/Participant.h"
#include "Coordination/TimeUtils.h"
#include "Coordination/World.h"
#include "Core/Time.h"

#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::coordination::test {

inline core::Instant utc(int year, int month, int day, int hour, int minute = 0)
{
    const core::LocalDate date{year, month, day};
    return core::Instant(std::chrono::seconds(date.toEpochDays() * 86400 + hour * 3600 + minute * 60));
}

inline core::Interval span(int year, int month, int day, int hour, int minute, int durationMinutes)
{
    const core::Instant begin = utc(year, month, day, hour, minute);
    return core::Interval(begin, begin + std::chrono::minutes(durationMinutes));
}

inline core::FixedOffsetZoneConverter zone(int offsetMinutes)
{
    return core::FixedOffsetZoneConverter(std::chrono::minutes{offsetMinutes});
}

inline core::FixedOffsetZoneConverter utcZone()
{
    return zone(0);
}

inline core::Interval localSpan(core::LocalDate date, core::LocalTime begin, core::LocalTime end,
                                const core::TimeZoneConverter& converter, const std::string& timeZoneId)
{
    return core::Interval(instantAt(date, begin, converter, timeZoneId),
                          instantAt(date, end, converter, timeZoneId));
}

inline Participant makeParticipant(std::string id, std::string name, std::string timeZone = "UTC")
{
    Participant participant;
    participant.id = participantId(std::move(id));
    participant.displayName = std::move(name);
    participant.timeZoneId = std::move(timeZone);
    return participant;
}

inline AvailabilityEntry entry(core::Interval interval, AvailabilityState state, std::string note = {})
{
    return AvailabilityEntry{interval, state, std::move(note), false};
}

inline AvailabilitySubmission submission(std::string id, ParticipantId participant,
                                         std::vector<AvailabilityEntry> entries, std::string timeZone = "UTC")
{
    AvailabilitySubmission result;
    result.id = std::move(id);
    result.participant = std::move(participant);
    result.entries = std::move(entries);
    result.confirmed = true;
    result.timeZoneId = std::move(timeZone);
    if (!result.entries.empty()) {
        result.rangeBegin =
            core::LocalDate::fromEpochDays(result.entries.front().interval.begin().time_since_epoch().count() / 86400);
        result.rangeEnd =
            core::LocalDate::fromEpochDays(result.entries.back().interval.end().time_since_epoch().count() / 86400);
    }
    return result;
}

inline void addParticipant(CoordinationWorld& world, Participant participant)
{
    world.participants.push_back(std::move(participant));
}

inline void addSubmission(CoordinationWorld& world, AvailabilitySubmission value)
{
    world.submissions.push_back(std::move(value));
}

// Marks a participant Available for one interval.
inline void markAvailable(CoordinationWorld& world, const ParticipantId& id, core::Interval interval,
                          std::string timeZone = "UTC")
{
    addSubmission(world, submission(id.value() + "-availability", id,
                                    {entry(interval, AvailabilityState::Available)}, std::move(timeZone)));
}

inline void markState(CoordinationWorld& world, const ParticipantId& id, core::Interval interval,
                      AvailabilityState state, std::string timeZone = "UTC")
{
    addSubmission(world, submission(id.value() + "-availability", id,
                                    {entry(interval, state)}, std::move(timeZone)));
}

} // namespace equilorien::coordination::test
