#include "Application/RecurrenceSeries.h"
#include "Application/Workspace.h"
#include "Core/Uuid.h"
#include "TestHarness.h"

#include <algorithm>
#include <filesystem>
#include <string>

using namespace equilorien;
using namespace equilorien::application;
using namespace equilorien::core;

namespace {

struct TempWorkspace {
    TempWorkspace()
    {
        directory = std::filesystem::path("build") / ("recurrence-" + core::generateUuidV4());
        std::filesystem::create_directories(directory);
        path = (directory / "workspace.db").string();
        auto created = Workspace::createNew(path);
        workspace = created.take();
    }
    ~TempWorkspace()
    {
        workspace.reset();
        std::filesystem::remove_all(directory);
    }
    TempWorkspace(const TempWorkspace&) = delete;
    TempWorkspace& operator=(const TempWorkspace&) = delete;

    std::filesystem::path directory;
    std::string path;
    std::unique_ptr<Workspace> workspace;
};

RecurrenceSeries weeklySeries()
{
    RecurrenceSeries series;
    series.eventId = "event-1";
    series.seriesStart = LocalDate{2026, 1, 5}; // Monday
    series.length = Duration::fromMinutes(90);
    series.rule.frequency = scheduling::RecurrenceFrequency::Weekly;
    series.rule.interval = 1;
    series.rule.weekdays = {1, 3};
    series.rule.timeOfDay = LocalTime{16, 0, 0};
    series.rule.timeZoneId = "UTC";
    return series;
}

Instant instantOf(LocalDate date)
{
    return Instant(std::chrono::seconds(date.toEpochDays() * 86400));
}

Instant instantAt(LocalDate date, int hour)
{
    return instantOf(date) + std::chrono::hours(hour);
}

scheduling::ExpansionLimits januaryLimits()
{
    scheduling::ExpansionLimits limits;
    limits.horizon = Interval{instantOf(LocalDate{2026, 1, 1}), instantOf(LocalDate{2026, 2, 1})};
    limits.maxOccurrences = 100;
    return limits;
}

bool hasNominal(const std::vector<scheduling::RecurrenceOccurrence>& occurrences, LocalDate date)
{
    return std::any_of(occurrences.begin(), occurrences.end(),
                       [date](const scheduling::RecurrenceOccurrence& occurrence) {
                           return occurrence.nominalDate == date;
                       });
}

} // namespace

TEST(recurrence_series_round_trips_through_its_encoding)
{
    RecurrenceSeries series = weeklySeries();
    series.rule.until = LocalDate{2026, 3, 1};
    series.rule.countLimit = 10;
    series.rule.monthlyDay = 5;
    EXPECT_TRUE(excludeOccurrence(series, LocalDate{2026, 1, 7}).ok());
    EXPECT_TRUE(moveOccurrence(series, LocalDate{2026, 1, 12}, LocalDate{2026, 1, 13}).ok());

    const auto decoded = RecurrenceSeries::decode(series.encode());
    EXPECT_TRUE(decoded.has_value());
    EXPECT_EQ(decoded->eventId, std::string("event-1"));
    EXPECT_EQ(decoded->seriesStart.toIsoString(), std::string("2026-01-05"));
    EXPECT_EQ(decoded->length.minutes(), 90.0);
    EXPECT_TRUE(decoded->rule.frequency == scheduling::RecurrenceFrequency::Weekly);
    EXPECT_EQ(decoded->rule.weekdays.size(), std::size_t{2});
    EXPECT_EQ(decoded->rule.until->toIsoString(), std::string("2026-03-01"));
    EXPECT_EQ(decoded->rule.exceptions.size(), std::size_t{1});
    EXPECT_EQ(decoded->rule.overrides.size(), std::size_t{1});
    EXPECT_EQ(decoded->rule.overrides.at(LocalDate{2026, 1, 12}).toIsoString(), std::string("2026-01-13"));

    EXPECT_FALSE(RecurrenceSeries::decode("not a series").has_value());
    EXPECT_FALSE(RecurrenceSeries::decode("v1;event=;start=2026-01-05").has_value());
}

TEST(recurrence_series_applies_exceptions_and_moves)
{
    const FixedOffsetZoneConverter converter;
    RecurrenceSeries series = weeklySeries();
    EXPECT_TRUE(excludeOccurrence(series, LocalDate{2026, 1, 7}).ok());
    EXPECT_TRUE(moveOccurrence(series, LocalDate{2026, 1, 12}, LocalDate{2026, 1, 13}).ok());

    const auto occurrences = expandSeries(series, converter, januaryLimits());
    EXPECT_TRUE(occurrences.hasValue());
    EXPECT_TRUE(hasNominal(occurrences.value(), LocalDate{2026, 1, 5}));
    EXPECT_FALSE(hasNominal(occurrences.value(), LocalDate{2026, 1, 7}));

    bool movedSeen = false;
    for (const auto& occurrence : occurrences.value()) {
        if (occurrence.nominalDate == LocalDate{2026, 1, 12}) {
            movedSeen = true;
            EXPECT_TRUE(occurrence.moved);
            EXPECT_EQ(occurrence.interval.begin(), instantAt(LocalDate{2026, 1, 13}, 16));
        }
    }
    EXPECT_TRUE(movedSeen);
}

TEST(recurrence_series_restore_undoes_both_kinds_of_edit)
{
    RecurrenceSeries series = weeklySeries();
    EXPECT_TRUE(excludeOccurrence(series, LocalDate{2026, 1, 7}).ok());
    EXPECT_TRUE(moveOccurrence(series, LocalDate{2026, 1, 12}, LocalDate{2026, 1, 13}).ok());
    EXPECT_TRUE(restoreOccurrence(series, LocalDate{2026, 1, 7}).ok());
    EXPECT_TRUE(restoreOccurrence(series, LocalDate{2026, 1, 12}).ok());
    EXPECT_TRUE(series.rule.exceptions.empty());
    EXPECT_TRUE(series.rule.overrides.empty());
}

TEST(recurrence_series_refuses_two_occurrences_on_one_date)
{
    RecurrenceSeries series = weeklySeries();
    EXPECT_TRUE(moveOccurrence(series, LocalDate{2026, 1, 12}, LocalDate{2026, 1, 13}).ok());
    const auto conflict = moveOccurrence(series, LocalDate{2026, 1, 14}, LocalDate{2026, 1, 13});
    EXPECT_FALSE(conflict.ok());
    EXPECT_TRUE(conflict.error().code == ErrorCode::Conflict);
}

TEST(recurrence_series_is_stored_in_the_workspace)
{
    TempWorkspace temp;
    Workspace& workspace = *temp.workspace;

    const auto missing = loadRecurrenceSeries(workspace, "event-1");
    EXPECT_TRUE(missing.hasValue());
    EXPECT_FALSE(missing.value().has_value());

    RecurrenceSeries series = weeklySeries();
    EXPECT_TRUE(saveRecurrenceSeries(workspace, series).ok());
    const auto loaded = loadRecurrenceSeries(workspace, "event-1");
    EXPECT_TRUE(loaded.hasValue());
    EXPECT_TRUE(loaded.value().has_value());
    EXPECT_EQ(loaded.value()->eventId, std::string("event-1"));
    EXPECT_TRUE(loaded.value()->rule.frequency == scheduling::RecurrenceFrequency::Weekly);

    EXPECT_TRUE(removeRecurrenceSeries(workspace, "event-1").ok());
    const auto removed = loadRecurrenceSeries(workspace, "event-1");
    EXPECT_TRUE(removed.hasValue());
    EXPECT_FALSE(removed.value().has_value());
}
