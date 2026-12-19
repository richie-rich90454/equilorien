#pragma once

#include "Core/Types.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::core {

// A calendar date with no time zone: the right representation for all-day
// deadlines and local-time recurrence.
struct LocalDate {
    int year{1970};
    int month{1};
    int day{1};

    auto operator<=>(const LocalDate&) const = default;

    [[nodiscard]] static LocalDate fromEpochDays(std::int64_t days);
    [[nodiscard]] std::int64_t toEpochDays() const;
    [[nodiscard]] LocalDate addDays(std::int64_t days) const;
    // 1 = Monday ... 7 = Sunday.
    [[nodiscard]] int isoWeekday() const;
    [[nodiscard]] std::string toIsoString() const;
    [[nodiscard]] static std::optional<LocalDate> parseIso(const std::string& text);
};

// A wall-clock time of day, independent of date and zone.
struct LocalTime {
    int hour{0};
    int minute{0};
    int second{0};

    auto operator<=>(const LocalTime&) const = default;
};

// Half-open time interval [begin, end).
class Interval {
public:
    Interval() = default;
    Interval(Instant begin, Instant end);

    [[nodiscard]] static Interval unbounded();
    [[nodiscard]] Instant begin() const noexcept { return begin_; }
    [[nodiscard]] Instant end() const noexcept { return end_; }
    [[nodiscard]] bool isEmpty() const noexcept { return !unbounded_ && begin_ >= end_; }
    [[nodiscard]] bool isUnbounded() const noexcept { return unbounded_; }
    [[nodiscard]] Duration duration() const;
    [[nodiscard]] bool contains(Instant point) const noexcept;
    [[nodiscard]] bool overlaps(const Interval& other) const noexcept;
    [[nodiscard]] std::optional<Interval> intersection(const Interval& other) const;
    [[nodiscard]] std::vector<Interval> subtract(const Interval& other) const;

private:
    Instant begin_{};
    Instant end_{};
    bool unbounded_{false};
};

// A named local commitment ("every Monday 16:00 in Europe/Berlin") is not an
// instant; this type marks the difference.
struct ZonedDateTime {
    LocalDate date;
    LocalTime time;
    std::string timeZoneId;
};

// Narrow adapter for the platform time-zone database.
class TimeZoneConverter {
public:
    virtual ~TimeZoneConverter() = default;

    // Returns nullopt for nonexistent local times (DST gaps).
    [[nodiscard]] virtual std::optional<Instant> toInstant(const ZonedDateTime& local) const = 0;
    [[nodiscard]] virtual ZonedDateTime toLocal(Instant instant, const std::string& timeZoneId) const = 0;
    [[nodiscard]] virtual bool isValidZone(const std::string& timeZoneId) const = 0;
};

// UTC-only fallback used by the mathematical core and tests.
class FixedOffsetZoneConverter final : public TimeZoneConverter {
public:
    explicit FixedOffsetZoneConverter(std::chrono::minutes offset = std::chrono::minutes{0});

    [[nodiscard]] std::optional<Instant> toInstant(const ZonedDateTime& local) const override;
    [[nodiscard]] ZonedDateTime toLocal(Instant instant, const std::string& timeZoneId) const override;
    [[nodiscard]] bool isValidZone(const std::string& timeZoneId) const override;

private:
    std::chrono::minutes offset_;
};

[[nodiscard]] std::int64_t floorDiv(std::int64_t value, std::int64_t divisor);

} // namespace equilorien::core
