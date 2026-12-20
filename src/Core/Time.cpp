#include "Core/Time.h"

#include <algorithm>
#include <cstdio>
#include <limits>

namespace equilorien::core {

std::int64_t floorDiv(std::int64_t value, std::int64_t divisor)
{
    if (divisor == 0) {
        // No quotient exists; return 0 instead of trapping. Callers inside
        // date arithmetic always pass a positive constant divisor.
        return 0;
    }
    if (value == std::numeric_limits<std::int64_t>::min() && divisor == -1) {
        // The exact quotient 2^63 is not representable: saturate.
        return std::numeric_limits<std::int64_t>::max();
    }
    std::int64_t quotient = value / divisor;
    std::int64_t remainder = value % divisor;
    if ((remainder != 0) && ((remainder < 0) != (divisor < 0))) {
        --quotient;
    }
    return quotient;
}

namespace {

bool isLeapYear(int year) { return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0); }

int daysInMonth(int year, int month)
{
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2 && isLeapYear(year)) {
        return 29;
    }
    if (month < 1 || month > 12) {
        return 30;
    }
    return kDays[month - 1];
}

} // namespace

LocalDate LocalDate::fromEpochDays(std::int64_t days)
{
    // Howard Hinnant's civil_from_days algorithm.
    days += 719468;
    const std::int64_t era = floorDiv(days, 146097);
    const std::int64_t doe = days - era * 146097;
    const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t y = yoe + era * 400;
    const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const std::int64_t mp = (5 * doy + 2) / 153;
    const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
    const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
    return LocalDate{static_cast<int>(m <= 2 ? y + 1 : y), static_cast<int>(m), static_cast<int>(d)};
}

std::int64_t LocalDate::toEpochDays() const
{
    // Howard Hinnant's days_from_civil algorithm.
    const std::int64_t y = static_cast<std::int64_t>(year) - (month <= 2 ? 1 : 0);
    const std::int64_t era = floorDiv(y, 400);
    const std::int64_t yoe = y - era * 400;
    const std::int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

LocalDate LocalDate::addDays(std::int64_t days) const { return fromEpochDays(toEpochDays() + days); }

int LocalDate::isoWeekday() const
{
    // 1970-01-01 was a Thursday (4).
    const std::int64_t days = toEpochDays();
    const std::int64_t weekday = ((days % 7) + 7 + 3) % 7; // 0 = Monday
    return static_cast<int>(weekday) + 1;
}

std::string LocalDate::toIsoString() const
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d", year, month, day);
    return buffer;
}

std::optional<LocalDate> LocalDate::parseIso(const std::string& text)
{
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
        return std::nullopt;
    }
    try {
        LocalDate date{std::stoi(text.substr(0, 4)), std::stoi(text.substr(5, 2)), std::stoi(text.substr(8, 2))};
        if (date.month < 1 || date.month > 12 || date.day < 1 || date.day > daysInMonth(date.year, date.month)) {
            return std::nullopt;
        }
        return date;
    } catch (...) {
        return std::nullopt;
    }
}

Interval::Interval(Instant begin, Instant end) : begin_(begin), end_(end) {}

Interval Interval::unbounded()
{
    Interval interval;
    interval.unbounded_ = true;
    return interval;
}

Duration Interval::duration() const
{
    if (unbounded_) {
        return Duration::zero();
    }
    return Duration(std::chrono::duration_cast<std::chrono::seconds>(end_ - begin_));
}

bool Interval::contains(Instant point) const noexcept
{
    if (unbounded_) {
        return true;
    }
    return begin_ <= point && point < end_;
}

bool Interval::overlaps(const Interval& other) const noexcept
{
    if (unbounded_ || other.unbounded_) {
        return true;
    }
    return begin_ < other.end_ && other.begin_ < end_;
}

std::optional<Interval> Interval::intersection(const Interval& other) const
{
    if (unbounded_) {
        return other;
    }
    if (other.unbounded_) {
        return *this;
    }
    const Instant begin = std::max(begin_, other.begin_);
    const Instant end = std::min(end_, other.end_);
    if (begin >= end) {
        return std::nullopt;
    }
    return Interval(begin, end);
}

std::vector<Interval> Interval::subtract(const Interval& other) const
{
    if (unbounded_) {
        return {};
    }
    if (other.unbounded_) {
        return {};
    }
    std::vector<Interval> pieces;
    if (!overlaps(other)) {
        pieces.push_back(*this);
        return pieces;
    }
    if (begin_ < other.begin_) {
        pieces.emplace_back(begin_, std::min(end_, other.begin_));
    }
    if (other.end_ < end_) {
        pieces.emplace_back(std::max(begin_, other.end_), end_);
    }
    return pieces;
}

FixedOffsetZoneConverter::FixedOffsetZoneConverter(std::chrono::minutes offset) : offset_(offset) {}

std::optional<Instant> FixedOffsetZoneConverter::toInstant(const ZonedDateTime& local) const
{
    const auto days = std::chrono::days(local.date.toEpochDays());
    const auto seconds = std::chrono::seconds(local.time.hour * 3600 + local.time.minute * 60 + local.time.second);
    return Instant(std::chrono::duration_cast<std::chrono::seconds>(days + seconds - offset_));
}

ZonedDateTime FixedOffsetZoneConverter::toLocal(Instant instant, const std::string& /*timeZoneId*/) const
{
    const auto shifted = instant + std::chrono::duration_cast<std::chrono::seconds>(offset_);
    const auto days = std::chrono::duration_cast<std::chrono::days>(shifted.time_since_epoch());
    const auto remainder = shifted.time_since_epoch() - days;
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(remainder).count();
    return ZonedDateTime{LocalDate::fromEpochDays(days.count()),
                         LocalTime{static_cast<int>(seconds / 3600), static_cast<int>((seconds % 3600) / 60),
                                   static_cast<int>(seconds % 60)},
                         "fixed-offset"};
}

bool FixedOffsetZoneConverter::isValidZone(const std::string& /*timeZoneId*/) const { return true; }

} // namespace equilorien::core
