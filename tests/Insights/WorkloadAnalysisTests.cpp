#include "Insights/WorkloadAnalysis.h"

#include "TestHarness.h"

#include <chrono>
#include <string>
#include <vector>

using equilorien::core::Duration;
using equilorien::core::Instant;
using equilorien::core::LocalDate;
using equilorien::insights::ObservationId;
using equilorien::insights::PostponementRecord;
using equilorien::insights::SessionOverrunObservation;
using equilorien::insights::WorkSessionRecord;
using equilorien::insights::WorkloadQuery;
using equilorien::insights::analyzeWorkload;

namespace {

Instant daysAfterEpoch(int days, int extraHours = 0)
{
    return Instant(std::chrono::seconds(
        static_cast<std::int64_t>(days) * 86400 + static_cast<std::int64_t>(extraHours) * 3600));
}

WorkSessionRecord session(
    const std::string& id,
    const std::string& type,
    const std::string& domain,
    double minutes,
    Instant startedAt)
{
    WorkSessionRecord record;
    record.responsibilityId = id;
    record.responsibilityTypeId = type;
    record.domainId = domain;
    record.length = Duration::fromMinutes(minutes);
    record.startedAt = startedAt;
    return record;
}

SessionOverrunObservation overrun(
    const std::string& id,
    double plannedMinutes,
    double actualMinutes,
    Instant completedAt)
{
    SessionOverrunObservation record;
    record.id = ObservationId(id);
    record.responsibilityTypeId = "study";
    record.domainId = "academics";
    record.planned = Duration::fromMinutes(plannedMinutes);
    record.actual = Duration::fromMinutes(actualMinutes);
    record.completedAt = completedAt;
    return record;
}

PostponementRecord postponement(const std::string& responsibilityId, Instant at)
{
    PostponementRecord record;
    record.responsibilityId = responsibilityId;
    record.responsibilityTypeId = "study";
    record.domainId = "academics";
    record.postponedAt = at;
    return record;
}

} // namespace

TEST(workloadAggregatesByDomainTypeAndDay)
{
    std::vector<WorkSessionRecord> sessions;
    sessions.push_back(session("r1", "study", "academics", 30.0, daysAfterEpoch(0)));
    sessions.push_back(session("r2", "study", "academics", 60.0, daysAfterEpoch(1)));
    sessions.push_back(session("r3", "admin", "household", 90.0, daysAfterEpoch(2)));
    sessions.push_back(session("r4", "study", "academics", 120.0, daysAfterEpoch(2, 1)));
    sessions.push_back(session("r5", "study", "academics", 45.0, daysAfterEpoch(10)));

    std::vector<SessionOverrunObservation> overruns;
    overruns.push_back(overrun("o1", 30.0, 45.0, daysAfterEpoch(1)));
    overruns.push_back(overrun("o2", 45.0, 40.0, daysAfterEpoch(1)));
    overruns.push_back(overrun("o3", 30.0, 60.0, daysAfterEpoch(10)));

    std::vector<PostponementRecord> postponements;
    for (int i = 0; i < 3; ++i) {
        postponements.push_back(postponement("r1", daysAfterEpoch(i)));
    }
    for (int i = 0; i < 2; ++i) {
        postponements.push_back(postponement("r2", daysAfterEpoch(i)));
    }
    postponements.push_back(postponement("r3", daysAfterEpoch(10)));

    WorkloadQuery query;
    query.from = daysAfterEpoch(0);
    query.to = daysAfterEpoch(5);

    const auto report = analyzeWorkload(sessions, overruns, postponements, query);

    EXPECT_EQ(report.sessionCount, static_cast<std::size_t>(4));
    EXPECT_NEAR(report.totalMinutes.minutes(), 300.0, 1e-9);
    EXPECT_NEAR(report.medianSession.minutes(), 75.0, 1e-9);
    EXPECT_EQ(report.overrunCount, static_cast<std::size_t>(1));

    EXPECT_EQ(report.byDomain.size(), static_cast<std::size_t>(2));
    EXPECT_EQ(report.byDomain[0].key, std::string("academics"));
    EXPECT_NEAR(report.byDomain[0].total.minutes(), 210.0, 1e-9);
    EXPECT_EQ(report.byDomain[0].sessions, static_cast<std::size_t>(3));
    EXPECT_NEAR(report.byDomain[0].medianSession.minutes(), 60.0, 1e-9);
    EXPECT_EQ(report.byDomain[1].key, std::string("household"));
    EXPECT_NEAR(report.byDomain[1].total.minutes(), 90.0, 1e-9);

    EXPECT_EQ(report.byResponsibilityType.size(), static_cast<std::size_t>(2));
    EXPECT_EQ(report.byResponsibilityType[0].key, std::string("admin"));
    EXPECT_EQ(report.byResponsibilityType[1].key, std::string("study"));
    EXPECT_NEAR(report.byResponsibilityType[1].total.minutes(), 210.0, 1e-9);

    EXPECT_EQ(report.byDay.size(), static_cast<std::size_t>(3));
    EXPECT_EQ(report.byDay[0].day, (LocalDate{1970, 1, 1}));
    EXPECT_NEAR(report.byDay[0].total.minutes(), 30.0, 1e-9);
    EXPECT_NEAR(report.byDay[2].total.minutes(), 210.0, 1e-9);
    EXPECT_EQ(report.byDay[2].sessions, static_cast<std::size_t>(2));

    EXPECT_EQ(report.repeatedlyPostponed.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(report.repeatedlyPostponed[0].responsibilityId, std::string("r1"));
    EXPECT_EQ(report.repeatedlyPostponed[0].postponements, static_cast<std::size_t>(3));
}

TEST(workloadTrendUsesLeastSquaresSlope)
{
    std::vector<WorkSessionRecord> sessions;
    sessions.push_back(session("r1", "study", "academics", 30.0, daysAfterEpoch(0)));
    sessions.push_back(session("r2", "study", "academics", 60.0, daysAfterEpoch(1)));
    sessions.push_back(session("r3", "study", "academics", 90.0, daysAfterEpoch(2)));
    sessions.push_back(session("r4", "admin", "household", 20.0, daysAfterEpoch(2)));

    const auto report = analyzeWorkload(sessions, {}, {});

    EXPECT_EQ(report.trends.size(), static_cast<std::size_t>(3));
    EXPECT_EQ(report.trends[0].key, std::string("overall"));
    EXPECT_EQ(report.trends[0].daysWithData, static_cast<std::size_t>(3));
    // Daily totals are 30, 60 and 110 minutes: slope 40 minutes/day.
    EXPECT_NEAR(report.trends[0].minutesPerDay, 40.0, 1e-9);
    EXPECT_EQ(report.trends[0].description, std::string("increasing"));
    EXPECT_EQ(report.trends[1].key, std::string("academics"));
    // Academics daily totals are 30, 60, 90: slope 30 minutes/day.
    EXPECT_NEAR(report.trends[1].minutesPerDay, 30.0, 1e-9);
    EXPECT_EQ(report.trends[2].key, std::string("household"));
    EXPECT_EQ(report.trends[2].description, std::string("insufficient data"));
}

TEST(workloadRangeIsHalfOpen)
{
    std::vector<WorkSessionRecord> sessions;
    sessions.push_back(session("r1", "study", "academics", 30.0, daysAfterEpoch(4)));
    sessions.push_back(session("r2", "study", "academics", 60.0, daysAfterEpoch(5)));

    WorkloadQuery query;
    query.from = daysAfterEpoch(0);
    query.to = daysAfterEpoch(5);

    const auto report = analyzeWorkload(sessions, {}, {}, query);
    EXPECT_EQ(report.sessionCount, static_cast<std::size_t>(1));
    EXPECT_NEAR(report.totalMinutes.minutes(), 30.0, 1e-9);
}

TEST(workloadWithNoSessionsIsEmptyNotFabricated)
{
    const auto report = analyzeWorkload({}, {}, {});
    EXPECT_EQ(report.sessionCount, static_cast<std::size_t>(0));
    EXPECT_TRUE(report.totalMinutes.isZero());
    EXPECT_TRUE(report.medianSession.isZero());
    EXPECT_TRUE(report.byDomain.empty());
    EXPECT_TRUE(report.byDay.empty());
    EXPECT_TRUE(report.repeatedlyPostponed.empty());
    EXPECT_EQ(report.trends.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(report.trends[0].description, std::string("insufficient data"));
}
