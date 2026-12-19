#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/Recurrence.h"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::testing;

namespace {

int daysInMonth(int year, int month)
{
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (month == 2 && leap) {
        return 29;
    }
    return kDays[month - 1];
}

core::LocalDate lastSunday(int year, int month)
{
    const core::LocalDate last{year, month, daysInMonth(year, month)};
    return last.addDays(-(last.isoWeekday() % 7));
}

std::chrono::minutes offsetFor(core::LocalDate date)
{
    const core::LocalDate dstStart = lastSunday(date.year, 3);
    const core::LocalDate dstEnd = lastSunday(date.year, 10);
    const bool summer = date >= dstStart && date < dstEnd;
    return summer ? std::chrono::minutes(120) : std::chrono::minutes(60);
}

// Minimal DST-aware zone: UTC+1 in winter, UTC+2 in summer, switching on the
// last Sunday of March and October. Enough to prove local-time anchoring.
class TestDstConverter final : public core::TimeZoneConverter {
public:
    [[nodiscard]] std::optional<core::Instant> toInstant(const core::ZonedDateTime& local) const override
    {
        const auto offset = offsetFor(local.date);
        const auto seconds = local.date.toEpochDays() * 86400 + local.time.hour * 3600
            + local.time.minute * 60 + local.time.second;
        return core::Instant(std::chrono::seconds(seconds) - offset);
    }

    [[nodiscard]] core::ZonedDateTime toLocal(core::Instant instant, const std::string&) const override
    {
        for (const auto offset : {std::chrono::minutes(60), std::chrono::minutes(120)}) {
            const auto shifted = instant + offset;
            const auto sinceEpoch = shifted.time_since_epoch();
            const auto days = std::chrono::duration_cast<std::chrono::days>(sinceEpoch);
            const auto remainder = sinceEpoch - days;
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(remainder).count();
            const core::LocalDate date = core::LocalDate::fromEpochDays(days.count());
            if (offsetFor(date) == offset) {
                return core::ZonedDateTime{
                    date,
                    core::LocalTime{static_cast<int>(seconds / 3600), static_cast<int>((seconds % 3600) / 60),
                                    static_cast<int>(seconds % 60)},
                    "test/dst"};
            }
        }
        return core::ZonedDateTime{};
    }

    [[nodiscard]] bool isValidZone(const std::string&) const override { return true; }
};

scheduling::RecurrenceRule rule(scheduling::RecurrenceFrequency frequency, int hour, int minute)
{
    scheduling::RecurrenceRule rule;
    rule.frequency = frequency;
    rule.timeOfDay = core::LocalTime{hour, minute, 0};
    rule.timeZoneId = "UTC";
    return rule;
}

} // namespace

TEST(recurrenceDailyOnWeekdays)
{
    auto r = rule(scheduling::RecurrenceFrequency::Daily, 9, 0);
    r.weekdays = {1, 2, 3, 4, 5};
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2026, 3, 2), utc(2026, 3, 9));
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 3, 2},
                                               core::Duration::fromMinutes(60), converter, limits);
    EXPECT_TRUE(result.hasValue());
    const auto& occurrences = result.value();
    EXPECT_EQ(occurrences.size(), 5u);
    EXPECT_EQ(occurrences.front().nominalDate, (core::LocalDate{2026, 3, 2}));
    EXPECT_EQ(occurrences.back().nominalDate, (core::LocalDate{2026, 3, 6}));
}

TEST(recurrenceAlternatingWeeks)
{
    auto r = rule(scheduling::RecurrenceFrequency::Weekly, 10, 0);
    r.interval = 2;
    r.until = core::LocalDate{2026, 3, 31};
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2026, 3, 1), utc(2026, 4, 30));
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 3, 2},
                                               core::Duration::fromMinutes(60), converter, limits);
    EXPECT_TRUE(result.hasValue());
    const auto& occurrences = result.value();
    EXPECT_EQ(occurrences.size(), 3u);
    EXPECT_EQ(occurrences[0].nominalDate, (core::LocalDate{2026, 3, 2}));
    EXPECT_EQ(occurrences[1].nominalDate, (core::LocalDate{2026, 3, 16}));
    EXPECT_EQ(occurrences[2].nominalDate, (core::LocalDate{2026, 3, 30}));
}

TEST(recurrenceKeepsLocalTimeAcrossDst)
{
    auto r = rule(scheduling::RecurrenceFrequency::Weekly, 16, 0);
    r.timeZoneId = "test/dst";
    r.until = core::LocalDate{2026, 4, 6};
    const TestDstConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2026, 3, 1), utc(2026, 4, 30));
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 3, 2},
                                               core::Duration::fromMinutes(60), converter, limits);
    EXPECT_TRUE(result.hasValue());
    const auto& occurrences = result.value();
    EXPECT_EQ(occurrences.size(), 6u);
    for (const auto& occurrence : occurrences) {
        EXPECT_EQ(converter.toLocal(occurrence.interval.begin(), "test/dst").time.hour, 16);
    }
    // The week crossing the spring transition is one hour shorter.
    EXPECT_EQ(occurrences[4].interval.begin() - occurrences[3].interval.begin(), std::chrono::hours(167));
}

TEST(recurrenceMonthlyClampsToMonthEnd)
{
    auto r = rule(scheduling::RecurrenceFrequency::Monthly, 9, 0);
    r.until = core::LocalDate{2026, 5, 31};
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2026, 1, 1), utc(2026, 6, 1));
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 1, 31},
                                               core::Duration::fromMinutes(30), converter, limits);
    EXPECT_TRUE(result.hasValue());
    const auto& occurrences = result.value();
    EXPECT_EQ(occurrences.size(), 5u);
    const std::vector<int> expectedDays{31, 28, 31, 30, 31};
    for (std::size_t i = 0; i < occurrences.size() && i < expectedDays.size(); ++i) {
        EXPECT_EQ(occurrences[i].nominalDate.day, expectedDays[i]);
    }
}

TEST(recurrenceMonthlyDay29InLeapYear)
{
    auto r = rule(scheduling::RecurrenceFrequency::Monthly, 9, 0);
    r.until = core::LocalDate{2024, 3, 31};
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2024, 1, 1), utc(2024, 4, 1));
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2024, 1, 29},
                                               core::Duration::fromMinutes(30), converter, limits);
    EXPECT_TRUE(result.hasValue());
    const auto& occurrences = result.value();
    EXPECT_EQ(occurrences.size(), 3u);
    EXPECT_EQ(occurrences[1].nominalDate, (core::LocalDate{2024, 2, 29}));
}

TEST(recurrenceYearlyFeb29)
{
    auto r = rule(scheduling::RecurrenceFrequency::Yearly, 9, 0);
    r.until = core::LocalDate{2027, 12, 31};
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2024, 1, 1), utc(2028, 1, 1));
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2024, 2, 29},
                                               core::Duration::fromMinutes(30), converter, limits);
    EXPECT_TRUE(result.hasValue());
    const auto& occurrences = result.value();
    EXPECT_EQ(occurrences.size(), 4u);
    EXPECT_EQ(occurrences[0].nominalDate, (core::LocalDate{2024, 2, 29}));
    EXPECT_EQ(occurrences[1].nominalDate, (core::LocalDate{2025, 2, 28}));
    EXPECT_EQ(occurrences[3].nominalDate, (core::LocalDate{2027, 2, 28}));
}

TEST(recurrenceExceptionsAndOverrides)
{
    auto r = rule(scheduling::RecurrenceFrequency::Weekly, 16, 0);
    r.until = core::LocalDate{2026, 3, 23};
    r.exceptions = {core::LocalDate{2026, 3, 9}};
    r.overrides = {{core::LocalDate{2026, 3, 16}, core::LocalDate{2026, 3, 17}}};
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2026, 3, 1), utc(2026, 4, 1));
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 3, 2},
                                               core::Duration::fromMinutes(60), converter, limits);
    EXPECT_TRUE(result.hasValue());
    const auto& occurrences = result.value();
    EXPECT_EQ(occurrences.size(), 3u);
    EXPECT_EQ(occurrences[0].nominalDate, (core::LocalDate{2026, 3, 2}));
    EXPECT_EQ(occurrences[1].nominalDate, (core::LocalDate{2026, 3, 16}));
    EXPECT_TRUE(occurrences[1].moved);
    EXPECT_EQ(converter.toLocal(occurrences[1].interval.begin(), "UTC").date, (core::LocalDate{2026, 3, 17}));
    EXPECT_EQ(occurrences[2].nominalDate, (core::LocalDate{2026, 3, 23}));
}

TEST(recurrenceCountAndUntilLimits)
{
    const core::FixedOffsetZoneConverter converter;
    {
        auto r = rule(scheduling::RecurrenceFrequency::Daily, 9, 0);
        r.countLimit = 3;
        scheduling::ExpansionLimits limits; // no horizon: the count bounds it
        auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 3, 2},
                                                   core::Duration::fromMinutes(60), converter, limits);
        EXPECT_TRUE(result.hasValue());
        EXPECT_EQ(result.value().size(), 3u);
    }
    {
        auto r = rule(scheduling::RecurrenceFrequency::Daily, 9, 0);
        r.countLimit = 10;
        r.until = core::LocalDate{2026, 3, 4};
        scheduling::ExpansionLimits limits;
        limits.horizon = span(utc(2026, 3, 1), utc(2026, 4, 1));
        auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 3, 2},
                                                   core::Duration::fromMinutes(60), converter, limits);
        EXPECT_TRUE(result.hasValue());
        EXPECT_EQ(result.value().size(), 3u);
    }
}

TEST(recurrenceBoundedExpansionReturnsExplicitError)
{
    auto r = rule(scheduling::RecurrenceFrequency::Daily, 9, 0);
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = span(utc(2026, 1, 1), utc(2027, 1, 1));
    limits.maxOccurrences = 10;
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 1, 1},
                                               core::Duration::fromMinutes(60), converter, limits);
    EXPECT_FALSE(result.hasValue());
    EXPECT_EQ(result.error().code, core::ErrorCode::ResourceExhausted);
}

TEST(recurrenceRefusesUnboundedExpansion)
{
    auto r = rule(scheduling::RecurrenceFrequency::Daily, 9, 0);
    const core::FixedOffsetZoneConverter converter;
    scheduling::ExpansionLimits limits;
    auto result = scheduling::expandRecurrence(r, core::LocalDate{2026, 3, 2},
                                               core::Duration::fromMinutes(60), converter, limits);
    EXPECT_FALSE(result.hasValue());
    EXPECT_EQ(result.error().code, core::ErrorCode::InvalidArgument);
}
