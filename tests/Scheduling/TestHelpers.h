#pragma once

#include "Core/Time.h"

#include <chrono>
#include <cstdint>

namespace equilorien::testing {

inline core::Instant utc(int year, int month, int day, int hour = 0, int minute = 0)
{
    return core::Instant(std::chrono::seconds(core::LocalDate{year, month, day}.toEpochDays() * 86400
                                             + static_cast<std::int64_t>(hour) * 3600
                                             + static_cast<std::int64_t>(minute) * 60));
}

inline core::Interval span(core::Instant begin, core::Instant end)
{
    return core::Interval(begin, end);
}

} // namespace equilorien::testing
