#pragma once

#include "Core/Time.h"
#include "Core/Types.h"
#include "Insights/Observations.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::insights {

// One completed work session. plannedLength is optional because not every
// session was planned in advance.
struct WorkSessionRecord {
    std::string responsibilityId;
    std::string responsibilityTypeId;
    std::string domainId;
    core::Duration length;
    core::Instant startedAt{};
    std::optional<core::Duration> plannedLength;
};

// A responsibility was postponed at the given time. Several records for the
// same responsibility count as repeated postponement.
struct PostponementRecord {
    std::string responsibilityId;
    std::string responsibilityTypeId;
    std::string domainId;
    core::Instant postponedAt{};
};

struct WorkloadQuery {
    // Half-open [from, to). Absent bounds are unbounded.
    std::optional<core::Instant> from;
    std::optional<core::Instant> to;
    // A responsibility postponed at least this many times in the range is
    // "repeatedly postponed".
    std::size_t repeatedPostponementThreshold{3};

    [[nodiscard]] bool contains(core::Instant instant) const
    {
        if (from && instant < *from) {
            return false;
        }
        if (to && instant >= *to) {
            return false;
        }
        return true;
    }
};

struct WorkloadAggregate {
    std::string key;
    core::Duration total;
    std::size_t sessions{0};
    core::Duration medianSession;
};

struct DailyWorkload {
    core::LocalDate day;
    core::Duration total;
    std::size_t sessions{0};
};

// A simple least-squares trend over daily totals. Description is one of
// "increasing", "decreasing", "flat" or "insufficient data".
struct WorkloadTrend {
    std::string key; // "overall" or a domain id
    double minutesPerDay{0.0};
    std::size_t daysWithData{0};
    std::string description;
};

struct PostponedResponsibility {
    std::string responsibilityId;
    std::string responsibilityTypeId;
    std::string domainId;
    std::size_t postponements{0};
};

struct WorkloadReport {
    std::size_t sessionCount{0};
    core::Duration totalMinutes;
    core::Duration medianSession;
    std::vector<WorkloadAggregate> byDomain;
    std::vector<WorkloadAggregate> byResponsibilityType;
    std::vector<DailyWorkload> byDay;
    // Number of SessionOverrunObservation records in range that actually
    // overran. A session record never counts twice.
    std::size_t overrunCount{0};
    std::vector<PostponedResponsibility> repeatedlyPostponed;
    std::vector<WorkloadTrend> trends; // "overall" first, then per domain
};

[[nodiscard]] WorkloadReport analyzeWorkload(
    const std::vector<WorkSessionRecord>& sessions,
    const std::vector<SessionOverrunObservation>& overruns,
    const std::vector<PostponementRecord>& postponements,
    const WorkloadQuery& query = {});

} // namespace equilorien::insights
