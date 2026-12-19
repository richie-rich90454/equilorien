#pragma once

#include "Core/Time.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace equilorien::coordination {

using core::Duration;
using core::Instant;
using core::Interval;
using core::LocalDate;
using core::LocalTime;
using core::TimeZoneConverter;

// Builds an instant from a local wall clock. A nonexistent local time (DST gap)
// falls back to a UTC reading of the same wall clock so ingestion never drops a
// declared window silently; callers that care can detect the gap themselves.
[[nodiscard]] inline Instant instantAt(LocalDate date, LocalTime time, const TimeZoneConverter& converter,
                                       const std::string& timeZoneId)
{
    if (const auto value = converter.toInstant(core::ZonedDateTime{date, time, timeZoneId})) {
        return *value;
    }
    return Instant(std::chrono::seconds(date.toEpochDays() * 86400 + time.hour * 3600 + time.minute * 60 + time.second));
}

[[nodiscard]] inline LocalDate dateAt(Instant instant, const TimeZoneConverter& converter, const std::string& timeZoneId)
{
    return converter.toLocal(instant, timeZoneId).date;
}

[[nodiscard]] inline bool isValidInterval(const Interval& interval)
{
    return !interval.isUnbounded() && interval.begin() < interval.end();
}

// True when inner is fully contained in outer.
[[nodiscard]] inline bool covers(const Interval& outer, const Interval& inner)
{
    if (outer.isUnbounded()) {
        return true;
    }
    if (inner.isUnbounded()) {
        return false;
    }
    return outer.begin() <= inner.begin() && inner.end() <= outer.end();
}

[[nodiscard]] inline Instant floorTo(Instant instant, std::chrono::minutes step)
{
    if (step.count() <= 0) {
        return instant;
    }
    const auto stepSeconds = std::chrono::duration_cast<std::chrono::seconds>(step).count();
    const auto seconds = instant.time_since_epoch().count();
    const auto floored = (seconds >= 0 ? seconds / stepSeconds : -((-seconds + stepSeconds - 1) / stepSeconds)) * stepSeconds;
    return Instant(std::chrono::seconds(floored));
}

[[nodiscard]] inline Instant ceilTo(Instant instant, std::chrono::minutes step)
{
    const Instant floored = floorTo(instant, step);
    return floored == instant ? instant : Instant(floored.time_since_epoch() + std::chrono::duration_cast<std::chrono::seconds>(step));
}

// Deterministic candidate starts on a grid. Used by every allocator so that a
// "no plan" answer is honestly reported as "none on this grid".
[[nodiscard]] inline std::vector<Instant> gridStarts(const Interval& window, Duration minimumDuration,
                                                    std::chrono::minutes step)
{
    std::vector<Instant> starts;
    if (!isValidInterval(window) || minimumDuration.isNegative() || minimumDuration.isZero()) {
        return starts;
    }
    const auto stepSeconds = std::chrono::duration_cast<std::chrono::seconds>(step).count();
    if (stepSeconds <= 0) {
        return starts;
    }
    const auto last = window.end() - std::chrono::seconds(minimumDuration.seconds());
    for (Instant start = ceilTo(window.begin(), step); start <= last; start += std::chrono::seconds(stepSeconds)) {
        starts.push_back(start);
    }
    return starts;
}

} // namespace equilorien::coordination
