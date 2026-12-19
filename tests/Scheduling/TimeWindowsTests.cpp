#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/TimeWindows.h"

using namespace equilorien;
using namespace equilorien::testing;
using scheduling::TimeWindowSet;

TEST(timeWindowSetMergesOverlappingAndAdjacent)
{
    TimeWindowSet set({span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)),
                       span(utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 11)),
                       span(utc(2026, 3, 2, 11), utc(2026, 3, 2, 12))});
    EXPECT_EQ(set.intervals().size(), 1u);
    EXPECT_EQ(set.intervals().front().begin(), utc(2026, 3, 2, 9));
    EXPECT_EQ(set.intervals().front().end(), utc(2026, 3, 2, 12));
}

TEST(timeWindowSetSubtractsBusyIntervals)
{
    TimeWindowSet set({span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12))});
    TimeWindowSet busy({span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 10, 30))});
    const auto free = set.subtracted(busy);
    EXPECT_EQ(free.intervals().size(), 2u);
    EXPECT_EQ(free.intervals()[0].begin(), utc(2026, 3, 2, 9));
    EXPECT_EQ(free.intervals()[0].end(), utc(2026, 3, 2, 10));
    EXPECT_EQ(free.intervals()[1].begin(), utc(2026, 3, 2, 10, 30));
    EXPECT_EQ(free.intervals()[1].end(), utc(2026, 3, 2, 12));
    EXPECT_EQ(free.totalDuration(), core::Duration::fromMinutes(150));
}

TEST(timeWindowSetIntersects)
{
    TimeWindowSet a({span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12))});
    TimeWindowSet b({span(utc(2026, 3, 2, 11), utc(2026, 3, 2, 13))});
    const auto intersection = a.intersection(b);
    EXPECT_EQ(intersection.intervals().size(), 1u);
    EXPECT_EQ(intersection.intervals().front().begin(), utc(2026, 3, 2, 11));
    EXPECT_EQ(intersection.intervals().front().end(), utc(2026, 3, 2, 12));
}

TEST(computeFreeWindowsRespectsMinimumLength)
{
    TimeWindowSet availability({span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 18))});
    std::vector<core::Interval> busy{
        span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)),      // leaves 09:00-10:00 (60m)
        span(utc(2026, 3, 2, 11, 30), utc(2026, 3, 2, 18)),  // leaves 11:00-11:30 (30m)
    };
    const auto free = scheduling::computeFreeWindows(availability, busy, core::Duration::fromMinutes(45));
    EXPECT_EQ(free.intervals().size(), 1u);
    EXPECT_EQ(free.intervals().front().begin(), utc(2026, 3, 2, 9));
    EXPECT_EQ(free.intervals().front().end(), utc(2026, 3, 2, 10));

    const auto all = scheduling::computeFreeWindows(availability, busy, core::Duration::fromMinutes(30));
    EXPECT_EQ(all.intervals().size(), 2u);
}

TEST(timeWindowSetHandlesCrossMidnightWindow)
{
    TimeWindowSet set({span(utc(2026, 3, 2, 22), utc(2026, 3, 3, 2))});
    EXPECT_TRUE(set.contains(utc(2026, 3, 2, 22)));
    EXPECT_TRUE(set.contains(utc(2026, 3, 3, 1, 59)));
    EXPECT_FALSE(set.contains(utc(2026, 3, 3, 2)));

    set.remove(span(utc(2026, 3, 2, 23), utc(2026, 3, 2, 23, 30)));
    EXPECT_EQ(set.intervals().size(), 2u);
    EXPECT_TRUE(set.contains(utc(2026, 3, 3, 0, 30)));

    const auto fit = set.earliestFit(core::Duration::fromMinutes(90), utc(2026, 3, 2, 23, 15));
    EXPECT_TRUE(fit.has_value());
    EXPECT_EQ(*fit, utc(2026, 3, 2, 23, 30));
}

TEST(timeWindowSetEarliestFit)
{
    TimeWindowSet set({span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)),
                       span(utc(2026, 3, 2, 11), utc(2026, 3, 2, 13))});
    const auto fit = set.earliestFit(core::Duration::fromMinutes(90), utc(2026, 3, 2, 9, 30));
    EXPECT_TRUE(fit.has_value());
    EXPECT_EQ(*fit, utc(2026, 3, 2, 11));
    EXPECT_FALSE(set.earliestFit(core::Duration::fromMinutes(180), utc(2026, 3, 2, 9)).has_value());
}
