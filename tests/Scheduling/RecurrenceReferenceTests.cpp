// Differential test for recurrence expansion: the day-scanning implementation is
// compared with a reference that enumerates calendar periods (days, weeks,
// months) directly. A generated rule is only trusted when both agree, including
// count limits, exceptions, overrides and month-end clamping.

#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/Recurrence.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::testing;

namespace {

class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return state_ >> 33;
    }

    int range(int low, int high) { return low + static_cast<int>(next() % static_cast<std::uint64_t>(high - low + 1)); }

private:
    std::uint64_t state_;
};

int daysInMonth(int year, int month)
{
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : kDays[month - 1];
}

int lastSunday(int year, int month)
{
    const core::LocalDate last{year, month, daysInMonth(year, month)};
    return last.day - (last.isoWeekday() % 7);
}

std::chrono::minutes offsetFor(core::LocalDate date)
{
    const core::LocalDate start{date.year, 3, lastSunday(date.year, 3)};
    const core::LocalDate end{date.year, 10, lastSunday(date.year, 10)};
    return (date >= start && date < end) ? std::chrono::minutes(120) : std::chrono::minutes(60);
}

// A minimal DST-aware zone (UTC+1 winter, UTC+2 summer) so local-time
// anchoring is exercised without the platform time-zone database.
class DstConverter final : public core::TimeZoneConverter {
public:
    [[nodiscard]] std::optional<core::Instant> toInstant(const core::ZonedDateTime& local) const override
    {
        const auto seconds = local.date.toEpochDays() * 86400 + local.time.hour * 3600
            + local.time.minute * 60 + local.time.second;
        return core::Instant(std::chrono::seconds(seconds) - offsetFor(local.date));
    }

    [[nodiscard]] core::ZonedDateTime toLocal(core::Instant instant, const std::string&) const override
    {
        for (const auto offset : {std::chrono::minutes(60), std::chrono::minutes(120)}) {
            const auto shifted = instant + offset;
            const auto days = std::chrono::duration_cast<std::chrono::days>(shifted.time_since_epoch());
            const auto rest = std::chrono::duration_cast<std::chrono::seconds>(shifted.time_since_epoch() - days);
            const core::LocalDate date = core::LocalDate::fromEpochDays(days.count());
            if (offsetFor(date) == offset) {
                return core::ZonedDateTime{date,
                                           core::LocalTime{static_cast<int>(rest.count() / 3600),
                                                           static_cast<int>((rest.count() % 3600) / 60),
                                                           static_cast<int>(rest.count() % 60)},
                                           "test/dst"};
            }
        }
        return core::ZonedDateTime{};
    }

    [[nodiscard]] bool isValidZone(const std::string&) const override { return true; }
};

std::int64_t mondayOfWeek(core::LocalDate date) { return date.toEpochDays() - (date.isoWeekday() - 1); }

// Independent reference: enumerate whole periods instead of scanning days.
std::vector<core::LocalDate> referenceDates(const scheduling::RecurrenceRule& rule, core::LocalDate start,
                                           core::LocalDate end)
{
    std::vector<core::LocalDate> generated;
    switch (rule.frequency) {
    case scheduling::RecurrenceFrequency::Daily:
        for (core::LocalDate date = start; date <= end; date = date.addDays(rule.interval)) {
            if (rule.weekdays.empty()
                || std::find(rule.weekdays.begin(), rule.weekdays.end(), date.isoWeekday()) != rule.weekdays.end()) {
                generated.push_back(date);
            }
        }
        break;
    case scheduling::RecurrenceFrequency::Weekly: {
        std::vector<int> weekdays = rule.weekdays;
        if (weekdays.empty()) {
            weekdays = {start.isoWeekday()};
        }
        std::sort(weekdays.begin(), weekdays.end());
        for (int week = 0;; ++week) {
            const std::int64_t monday = mondayOfWeek(start) + static_cast<std::int64_t>(week) * 7 * rule.interval;
            bool any = false;
            for (const int weekday : weekdays) {
                const core::LocalDate date = core::LocalDate::fromEpochDays(monday + weekday - 1);
                if (date >= start && date <= end) {
                    generated.push_back(date);
                    any = true;
                }
            }
            if (!any && monday > end.toEpochDays()) {
                break;
            }
        }
        break;
    }
    case scheduling::RecurrenceFrequency::Monthly: {
        for (int step = 0;; ++step) {
            const int monthIndex = (start.year * 12 + (start.month - 1)) + step * rule.interval;
            const int year = monthIndex / 12;
            const int month = monthIndex % 12 + 1;
            const int targetDay = rule.monthlyDay > 0 ? rule.monthlyDay : start.day;
            const core::LocalDate date{year, month, std::min(targetDay, daysInMonth(year, month))};
            if (date > end) {
                break;
            }
            if (date >= start) {
                generated.push_back(date);
            }
        }
        break;
    }
    case scheduling::RecurrenceFrequency::Yearly: {
        for (int step = 0;; ++step) {
            const int year = start.year + step * rule.interval;
            const core::LocalDate date{year, start.month, std::min(start.day, daysInMonth(year, start.month))};
            if (date > end) {
                break;
            }
            if (date >= start) {
                generated.push_back(date);
            }
        }
        break;
    }
    }
    if (rule.countLimit > 0 && generated.size() > static_cast<std::size_t>(rule.countLimit)) {
        generated.resize(static_cast<std::size_t>(rule.countLimit));
    }
    std::vector<core::LocalDate> kept;
    for (const core::LocalDate& date : generated) {
        if (std::find(rule.exceptions.begin(), rule.exceptions.end(), date) != rule.exceptions.end()) {
            continue;
        }
        kept.push_back(date);
    }
    return kept;
}

} // namespace

TEST(recurrence_matches_period_reference_for_daily_rules)
{
    Rng rng{0xDA11};
    const core::FixedOffsetZoneConverter converter;
    for (int instance = 0; instance < 60; ++instance) {
        scheduling::RecurrenceRule rule;
        rule.frequency = scheduling::RecurrenceFrequency::Daily;
        rule.interval = rng.range(1, 4);
        rule.timeOfDay = core::LocalTime{9, 0, 0};
        rule.timeZoneId = "UTC";
        if (rng.range(0, 1) == 1) {
            rule.weekdays = {};
            for (int day = 1; day <= 7; ++day) {
                if (rng.range(0, 2) == 0) {
                    rule.weekdays.push_back(day);
                }
            }
        }
        const core::LocalDate start{2026, rng.range(1, 12), rng.range(1, 28)};
        const core::LocalDate end = start.addDays(rng.range(1, 60));
        rule.until = end;
        scheduling::ExpansionLimits limits;
        limits.horizon = span(utc(start.year, start.month, start.day),
                              utc(end.year, end.month, end.day) + std::chrono::hours(48));
        const auto result = scheduling::expandRecurrence(rule, start, core::Duration::fromMinutes(30), converter, limits);
        EXPECT_TRUE(result.hasValue());
        if (!result.hasValue()) {
            continue;
        }
        const std::vector<core::LocalDate> expected = referenceDates(rule, start, end);
        EXPECT_EQ(result.value().size(), expected.size());
        for (std::size_t i = 0; i < expected.size() && i < result.value().size(); ++i) {
            EXPECT_EQ(result.value()[i].nominalDate, expected[i]);
        }
    }
}

TEST(recurrence_matches_period_reference_for_weekly_rules)
{
    Rng rng{0xEE7};
    const core::FixedOffsetZoneConverter converter;
    for (int instance = 0; instance < 60; ++instance) {
        scheduling::RecurrenceRule rule;
        rule.frequency = scheduling::RecurrenceFrequency::Weekly;
        rule.interval = rng.range(1, 3);
        rule.timeOfDay = core::LocalTime{16, 30, 0};
        rule.timeZoneId = "UTC";
        for (int day = 1; day <= 7; ++day) {
            if (rng.range(0, 2) == 0) {
                rule.weekdays.push_back(day);
            }
        }
        const core::LocalDate start{2026, rng.range(1, 11), rng.range(1, 28)};
        const core::LocalDate end = start.addDays(rng.range(7, 120));
        rule.until = end;
        if (rng.range(0, 1) == 1) {
            rule.exceptions = {start.addDays(rng.range(0, 20))};
        }
        scheduling::ExpansionLimits limits;
        limits.horizon = span(utc(start.year, start.month, start.day),
                              utc(end.year, end.month, end.day) + std::chrono::hours(48));
        const auto result = scheduling::expandRecurrence(rule, start, core::Duration::fromMinutes(45), converter, limits);
        EXPECT_TRUE(result.hasValue());
        if (!result.hasValue()) {
            continue;
        }
        const std::vector<core::LocalDate> expected = referenceDates(rule, start, end);
        EXPECT_EQ(result.value().size(), expected.size());
        for (std::size_t i = 0; i < expected.size() && i < result.value().size(); ++i) {
            EXPECT_EQ(result.value()[i].nominalDate, expected[i]);
        }
    }
}

TEST(recurrence_matches_period_reference_for_monthly_rules)
{
    Rng rng{0x0E7};
    const core::FixedOffsetZoneConverter converter;
    for (int instance = 0; instance < 60; ++instance) {
        scheduling::RecurrenceRule rule;
        rule.frequency = scheduling::RecurrenceFrequency::Monthly;
        rule.interval = rng.range(1, 3);
        rule.timeOfDay = core::LocalTime{8, 15, 0};
        rule.timeZoneId = "UTC";
        rule.monthlyDay = rng.range(0, 1) == 1 ? rng.range(1, 31) : 0;
        // Start on a month-end date to exercise clamping.
        const int month = rng.range(1, 10);
        const core::LocalDate start{2025, month, daysInMonth(2025, month)};
        const core::LocalDate end = start.addDays(rng.range(30, 400));
        rule.until = end;
        if (rng.range(0, 1) == 1) {
            rule.overrides = {{start, start.addDays(2)}};
        }
        scheduling::ExpansionLimits limits;
        limits.horizon = span(utc(start.year, start.month, start.day),
                              utc(end.year, end.month, end.day) + std::chrono::hours(48));
        const auto result = scheduling::expandRecurrence(rule, start, core::Duration::fromMinutes(30), converter, limits);
        EXPECT_TRUE(result.hasValue());
        if (!result.hasValue()) {
            continue;
        }
        const std::vector<core::LocalDate> expected = referenceDates(rule, start, end);
        EXPECT_EQ(result.value().size(), expected.size());
        for (std::size_t i = 0; i < expected.size() && i < result.value().size(); ++i) {
            EXPECT_EQ(result.value()[i].nominalDate, expected[i]);
        }
    }
}

TEST(recurrence_count_limit_applies_before_exceptions)
{
    scheduling::RecurrenceRule rule;
    rule.frequency = scheduling::RecurrenceFrequency::Daily;
    rule.timeOfDay = core::LocalTime{9, 0, 0};
    rule.timeZoneId = "UTC";
    rule.countLimit = 3;
    rule.exceptions = {core::LocalDate{2026, 1, 2}};
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    const auto result = scheduling::expandRecurrence(rule, core::LocalDate{2026, 1, 1},
                                                     core::Duration::fromMinutes(30), converter, limits);
    EXPECT_TRUE(result.hasValue());
    if (result.hasValue()) {
        // The exception removes the second generated occurrence; the count
        // still consumed it, so only two occurrences survive.
        EXPECT_EQ(result.value().size(), std::size_t{2});
        EXPECT_EQ(result.value()[0].nominalDate, (core::LocalDate{2026, 1, 1}));
        EXPECT_EQ(result.value()[1].nominalDate, (core::LocalDate{2026, 1, 3}));
    }
}

TEST(recurrence_keeps_wall_clock_time_across_dst_transitions)
{
    scheduling::RecurrenceRule rule;
    rule.frequency = scheduling::RecurrenceFrequency::Weekly;
    rule.timeOfDay = core::LocalTime{16, 0, 0};
    rule.timeZoneId = "test/dst";
    rule.until = core::LocalDate{2026, 4, 20};
    const DstConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2026, 3, 1), utc(2026, 5, 1));
    const auto result = scheduling::expandRecurrence(rule, core::LocalDate{2026, 3, 2},
                                                     core::Duration::fromMinutes(60), converter, limits);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    for (const auto& occurrence : result.value()) {
        EXPECT_EQ(converter.toLocal(occurrence.interval.begin(), "test/dst").time.hour, 16);
    }
    // The week that crosses the spring-forward transition loses an hour of UTC.
    bool sawShortWeek = false;
    for (std::size_t i = 1; i < result.value().size(); ++i) {
        const auto gap = result.value()[i].interval.begin() - result.value()[i - 1].interval.begin();
        EXPECT_TRUE(gap == std::chrono::hours(167) || gap == std::chrono::hours(168));
        sawShortWeek = sawShortWeek || gap == std::chrono::hours(167);
    }
    EXPECT_TRUE(sawShortWeek);
}
