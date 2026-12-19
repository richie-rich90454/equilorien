#include "Insights/WorkloadAnalysis.h"

#include "Insights/Statistics.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

namespace equilorien::insights {

namespace {

core::LocalDate dayOf(core::Instant instant)
{
    const auto days = std::chrono::floor<std::chrono::days>(instant);
    return core::LocalDate::fromEpochDays(days.time_since_epoch().count());
}

core::Duration medianDuration(std::vector<core::Duration> durations)
{
    if (durations.empty()) {
        return core::Duration::zero();
    }
    std::sort(durations.begin(), durations.end());
    const std::size_t size = durations.size();
    if (size % 2 == 1) {
        return durations[size / 2];
    }
    return core::Duration::fromMinutes(0.5 * (durations[size / 2 - 1].minutes() + durations[size / 2].minutes()));
}

WorkloadTrend trendFor(const std::string& key, const std::map<core::LocalDate, double>& dailyMinutes)
{
    WorkloadTrend trend;
    trend.key = key;
    trend.daysWithData = dailyMinutes.size();
    if (dailyMinutes.size() < 2) {
        trend.description = "insufficient data";
        return trend;
    }
    const std::int64_t firstDay = dailyMinutes.begin()->first.toEpochDays();
    std::vector<double> xs;
    std::vector<double> ys;
    xs.reserve(dailyMinutes.size());
    ys.reserve(dailyMinutes.size());
    for (const auto& [day, minutes] : dailyMinutes) {
        xs.push_back(static_cast<double>(day.toEpochDays() - firstDay));
        ys.push_back(minutes);
    }
    const auto slope = statistics::linearSlope(xs, ys);
    if (!slope) {
        trend.description = "insufficient data";
        return trend;
    }
    trend.minutesPerDay = *slope;
    if (*slope > 1e-9) {
        trend.description = "increasing";
    } else if (*slope < -1e-9) {
        trend.description = "decreasing";
    } else {
        trend.description = "flat";
    }
    return trend;
}

} // namespace

WorkloadReport analyzeWorkload(
    const std::vector<WorkSessionRecord>& sessions,
    const std::vector<SessionOverrunObservation>& overruns,
    const std::vector<PostponementRecord>& postponements,
    const WorkloadQuery& query)
{
    WorkloadReport report;

    struct GroupAccumulator {
        core::Duration total;
        std::vector<core::Duration> lengths;
    };

    std::map<std::string, GroupAccumulator> byDomain;
    std::map<std::string, GroupAccumulator> byType;
    std::map<core::LocalDate, DailyWorkload> byDay;
    std::map<core::LocalDate, double> overallDailyMinutes;
    std::map<std::string, std::map<core::LocalDate, double>> domainDailyMinutes;
    std::vector<core::Duration> sessionLengths;

    for (const auto& session : sessions) {
        if (!query.contains(session.startedAt) || session.length.isNegative()) {
            continue;
        }
        ++report.sessionCount;
        report.totalMinutes += session.length;
        sessionLengths.push_back(session.length);

        auto& domain = byDomain[session.domainId];
        domain.total += session.length;
        domain.lengths.push_back(session.length);

        auto& type = byType[session.responsibilityTypeId];
        type.total += session.length;
        type.lengths.push_back(session.length);

        const core::LocalDate day = dayOf(session.startedAt);
        auto& daily = byDay[day];
        daily.day = day;
        daily.total += session.length;
        ++daily.sessions;

        overallDailyMinutes[day] += session.length.minutes();
        domainDailyMinutes[session.domainId][day] += session.length.minutes();
    }

    report.medianSession = medianDuration(sessionLengths);

    for (auto& [key, group] : byDomain) {
        report.byDomain.push_back(
            WorkloadAggregate{key, group.total, group.lengths.size(), medianDuration(group.lengths)});
    }
    for (auto& [key, group] : byType) {
        report.byResponsibilityType.push_back(
            WorkloadAggregate{key, group.total, group.lengths.size(), medianDuration(group.lengths)});
    }
    for (const auto& [day, daily] : byDay) {
        (void)day;
        report.byDay.push_back(daily);
    }

    for (const auto& overrun : overruns) {
        if (query.contains(overrun.completedAt) && overrun.isOverrun()) {
            ++report.overrunCount;
        }
    }

    struct PostponementAccumulator {
        std::size_t count{0};
        std::string responsibilityTypeId;
        std::string domainId;
    };
    std::map<std::string, PostponementAccumulator> postponed;
    for (const auto& record : postponements) {
        if (!query.contains(record.postponedAt)) {
            continue;
        }
        auto& accumulator = postponed[record.responsibilityId];
        if (accumulator.count == 0) {
            accumulator.responsibilityTypeId = record.responsibilityTypeId;
            accumulator.domainId = record.domainId;
        }
        ++accumulator.count;
    }
    const std::size_t threshold = std::max<std::size_t>(1, query.repeatedPostponementThreshold);
    for (const auto& [responsibilityId, accumulator] : postponed) {
        if (accumulator.count >= threshold) {
            report.repeatedlyPostponed.push_back(PostponedResponsibility{
                responsibilityId, accumulator.responsibilityTypeId, accumulator.domainId, accumulator.count});
        }
    }
    std::sort(
        report.repeatedlyPostponed.begin(),
        report.repeatedlyPostponed.end(),
        [](const PostponedResponsibility& a, const PostponedResponsibility& b) {
            if (a.postponements != b.postponements) {
                return a.postponements > b.postponements;
            }
            return a.responsibilityId < b.responsibilityId;
        });

    report.trends.push_back(trendFor("overall", overallDailyMinutes));
    for (const auto& [domain, daily] : domainDailyMinutes) {
        report.trends.push_back(trendFor(domain, daily));
    }

    return report;
}

} // namespace equilorien::insights
