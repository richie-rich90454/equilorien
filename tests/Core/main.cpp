#include "TestHarness.h"

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"
#include "Core/Uuid.h"

#include <chrono>
#include <limits>
#include <set>
#include <string>

using namespace equilorien::core;

TEST(duration_preserves_semantics)
{
    const Duration ninety = Duration::fromMinutes(90);
    EXPECT_NEAR(ninety.minutes(), 90.0, 1e-9);
    EXPECT_EQ(ninety.seconds(), std::int64_t{5400});

    const Duration sum = ninety + Duration::fromMinutes(30);
    EXPECT_NEAR(sum.minutes(), 120.0, 1e-9);
    EXPECT_TRUE((ninety - Duration::fromMinutes(100)).isNegative());
    EXPECT_TRUE(Duration::zero().isZero());
}

TEST(percentage_and_percentage_points_are_distinct_types)
{
    const Percentage grade{92.0};
    const PercentagePoints change{1.3};
    EXPECT_NEAR(grade.value(), 92.0, 1e-9);
    EXPECT_NEAR(change.value(), 1.3, 1e-9);
    EXPECT_TRUE((PercentagePoints{1.0} + PercentagePoints{2.5}).value() == 3.5);
}

TEST(unknown_metric_remains_distinguishable_from_zero)
{
    const auto unknown = Metric<double>::unknown();
    EXPECT_TRUE(unknown.availability() == Availability::Unknown);
    EXPECT_FALSE(unknown.hasValue());

    const auto zero = Metric<double>::known(0.0);
    EXPECT_TRUE(zero.availability() == Availability::Known);
    EXPECT_TRUE(zero.hasValue());
    EXPECT_NEAR(zero.value(), 0.0, 1e-12);

    const auto notApplicable = Metric<double>::notApplicable();
    EXPECT_TRUE(notApplicable.availability() == Availability::NotApplicable);
    EXPECT_FALSE(notApplicable.hasValue());
}

TEST(provenance_is_retained)
{
    Provenance provenance;
    provenance.source = MetricSource::HistoricalData;
    provenance.author = "calibration";
    provenance.modelVersion = "1.2";
    const auto estimate = Metric<Duration>::estimated(Duration::fromMinutes(42), provenance);
    EXPECT_TRUE(estimate.availability() == Availability::Estimated);
    EXPECT_EQ(estimate.provenance().author, std::string("calibration"));
    EXPECT_EQ(estimate.provenance().modelVersion, std::string("1.2"));
}

TEST(result_carries_value_or_error)
{
    const Result<int> good{7};
    EXPECT_TRUE(good.hasValue());
    EXPECT_EQ(good.value(), 7);

    const Result<int> bad{makeError(ErrorCode::NotFound, "missing", "test")};
    EXPECT_FALSE(bad.hasValue());
    EXPECT_TRUE(bad.error().code == ErrorCode::NotFound);
    EXPECT_EQ(bad.error().describe(), std::string("test: missing"));

    const Status ok;
    EXPECT_TRUE(ok.ok());
    const Status failed{makeError(ErrorCode::Validation, "bad")};
    EXPECT_FALSE(failed.ok());
}

TEST(local_date_roundtrips_through_epoch_days)
{
    const LocalDate date{2026, 12, 19};
    EXPECT_EQ(LocalDate::fromEpochDays(date.toEpochDays()).toIsoString(), std::string("2026-12-19"));
    EXPECT_EQ(date.addDays(13).toIsoString(), std::string("2027-01-01"));
    EXPECT_EQ((LocalDate{2024, 2, 28}.addDays(1).toIsoString()), std::string("2024-02-29"));
    EXPECT_EQ((LocalDate{2023, 2, 28}.addDays(1).toIsoString()), std::string("2023-03-01"));
}

TEST(local_date_weekday_and_parsing)
{
    // 2026-12-19 is a Saturday (6).
    EXPECT_EQ((LocalDate{2026, 12, 19}.isoWeekday()), 6);
    EXPECT_EQ((LocalDate{1970, 1, 1}.isoWeekday()), 4);

    EXPECT_TRUE(LocalDate::parseIso("2026-12-19").has_value());
    EXPECT_FALSE(LocalDate::parseIso("2026-13-01").has_value());
    EXPECT_FALSE(LocalDate::parseIso("2023-02-29").has_value());
    EXPECT_FALSE(LocalDate::parseIso("19/12/2026").has_value());
}

TEST(interval_algebra_is_half_open)
{
    const Instant base{std::chrono::seconds{1000}};
    const Interval first{base, base + std::chrono::seconds{3600}};
    EXPECT_TRUE(first.contains(base));
    EXPECT_FALSE(first.contains(base + std::chrono::seconds{3600}));

    const Interval second{base + std::chrono::seconds{1800}, base + std::chrono::seconds{5400}};
    EXPECT_TRUE(first.overlaps(second));
    const auto overlap = first.intersection(second);
    EXPECT_TRUE(overlap.has_value());
    EXPECT_NEAR(overlap->duration().minutes(), 30.0, 1e-9);

    const Interval third{base + std::chrono::seconds{7200}, base + std::chrono::seconds{9000}};
    EXPECT_FALSE(first.overlaps(third));

    const auto pieces = first.subtract(second);
    EXPECT_EQ(pieces.size(), std::size_t{1});
    EXPECT_NEAR(pieces.front().duration().minutes(), 30.0, 1e-9);

    const auto middle = second.subtract(first);
    EXPECT_EQ(middle.size(), std::size_t{1});
    EXPECT_NEAR(middle.front().duration().minutes(), 30.0, 1e-9);
}

TEST(unbounded_interval_handling)
{
    const Interval unbounded = Interval::unbounded();
    EXPECT_TRUE(unbounded.isUnbounded());
    EXPECT_TRUE(unbounded.contains(Instant{}));
    const Interval bounded{Instant{}, Instant{std::chrono::seconds{60}}};
    EXPECT_TRUE(unbounded.overlaps(bounded));
    EXPECT_TRUE(unbounded.subtract(bounded).empty());
}

TEST(fixed_offset_conversion_roundtrips)
{
    const FixedOffsetZoneConverter converter{std::chrono::minutes{60}};
    const ZonedDateTime local{LocalDate{2026, 12, 19}, LocalTime{16, 30, 0}, "UTC+1"};
    const auto instant = converter.toInstant(local);
    EXPECT_TRUE(instant.has_value());
    const ZonedDateTime back = converter.toLocal(*instant, "UTC+1");
    EXPECT_EQ(back.date.toIsoString(), std::string("2026-12-19"));
    EXPECT_EQ(back.time.hour, 16);
    EXPECT_EQ(back.time.minute, 30);
}

TEST(fixed_offset_handles_negative_offsets_and_day_boundaries)
{
    const FixedOffsetZoneConverter converter{std::chrono::minutes{-300}};
    const ZonedDateTime midnight{LocalDate{2026, 1, 1}, LocalTime{0, 30, 0}, "UTC-5"};
    const auto instant = converter.toInstant(midnight);
    EXPECT_TRUE(instant.has_value());
    if (!instant.has_value()) {
        return;
    }
    const ZonedDateTime back = converter.toLocal(*instant, "UTC-5");
    EXPECT_EQ(back.date.toIsoString(), std::string("2026-01-01"));
    EXPECT_EQ(back.time.hour, 0);
    EXPECT_EQ(back.time.minute, 30);

    // A local time just before midnight maps to an earlier instant.
    const ZonedDateTime previous{LocalDate{2025, 12, 31}, LocalTime{23, 45, 0}, "UTC-5"};
    const auto previousInstant = converter.toInstant(previous);
    EXPECT_TRUE(previousInstant.has_value());
    if (previousInstant.has_value()) {
        EXPECT_TRUE(*previousInstant < *instant);
        EXPECT_EQ(converter.toLocal(*previousInstant, "UTC-5").date.toIsoString(),
                  std::string("2025-12-31"));
    }
}

TEST(floor_division_handles_negatives)
{
    EXPECT_EQ(floorDiv(7, 3), std::int64_t{2});
    EXPECT_EQ(floorDiv(-7, 3), std::int64_t{-3});
    EXPECT_EQ(floorDiv(7, -3), std::int64_t{-3});
    EXPECT_EQ(floorDiv(-7, -3), std::int64_t{2});
}

TEST(duration_conversion_saturates_instead_of_overflowing)
{
    // A plain static_cast<int64_t> would be undefined for these inputs.
    EXPECT_TRUE(Duration::fromMinutes(std::numeric_limits<double>::infinity()).seconds()
                == std::numeric_limits<std::int64_t>::max());
    EXPECT_TRUE(Duration::fromMinutes(-std::numeric_limits<double>::infinity()).seconds()
                == std::numeric_limits<std::int64_t>::min());
    EXPECT_TRUE(Duration::fromMinutes(std::nan("")).isZero());
    EXPECT_TRUE(Duration::fromMinutes(1e300).seconds() == std::numeric_limits<std::int64_t>::max());
    EXPECT_TRUE((Duration::fromMinutes(1) * 1e300).seconds() == std::numeric_limits<std::int64_t>::max());
    EXPECT_TRUE((Duration::fromMinutes(1) * std::nan("")).isZero());
    EXPECT_NEAR(Duration::fromMinutes(2.5).minutes(), 2.5, 1e-9);

    // Addition and subtraction saturate instead of wrapping.
    const Duration largest = Duration::fromSeconds(std::numeric_limits<std::int64_t>::max());
    const Duration smallest = Duration::fromSeconds(std::numeric_limits<std::int64_t>::min());
    EXPECT_EQ((largest + Duration::fromSeconds(1)).seconds(), std::numeric_limits<std::int64_t>::max());
    EXPECT_EQ((smallest - Duration::fromSeconds(1)).seconds(), std::numeric_limits<std::int64_t>::min());
}

TEST(floor_division_guard_cases)
{
    EXPECT_EQ(floorDiv(5, 0), std::int64_t{0});
    EXPECT_EQ(floorDiv(std::numeric_limits<std::int64_t>::min(), -1),
              std::numeric_limits<std::int64_t>::max());
}

TEST(uuid_generation_is_valid_and_unique)
{
    std::set<std::string> seen;
    for (int i = 0; i < 1000; ++i) {
        const std::string id = generateUuidV4();
        EXPECT_TRUE(isUuid(id));
        EXPECT_EQ(id[14], '4');
        EXPECT_TRUE(seen.insert(id).second);
    }
    EXPECT_FALSE(isUuid("not-a-uuid"));
    EXPECT_FALSE(isUuid(""));
}

int main()
{
    return equilorien::testing::runAll();
}
