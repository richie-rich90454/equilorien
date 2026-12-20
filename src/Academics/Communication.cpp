#include "Academics/Communication.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::academics {
namespace {

int rank(core::Ordinal value)
{
    return static_cast<int>(value) + 1;
}

std::int64_t secondsBetween(core::Instant from, core::Instant to)
{
    return std::chrono::duration_cast<std::chrono::seconds>(to - from).count();
}

} // namespace

core::Result<CommunicationTimeline> planCommunication(const CommunicationRequest& request,
                                                     core::Instant now)
{
    if (request.timeToSend.isNegative() || request.expectedResponseTime.isNegative()
        || request.dependentActivityLeadTime.isNegative() || request.followUpAfter.isNegative()
        || request.followUpTime.isNegative()) {
        return core::makeError(core::ErrorCode::InvalidArgument,
            "communication durations must not be negative");
    }

    CommunicationTimeline timeline;

    // First window with room for the whole send.
    std::vector<std::pair<core::Instant, core::Instant>> windows;
    for (const core::Interval& window : request.communicationWindows) {
        if (window.isUnbounded()) {
            windows.emplace_back(now, now + std::chrono::hours(24 * 365 * 100));
        } else if (!window.isEmpty()) {
            windows.emplace_back(window.begin(), window.end());
        }
    }
    std::sort(windows.begin(), windows.end());
    bool placed = false;
    core::Instant sendStart = now;
    if (windows.empty()) {
        placed = true;
    } else {
        for (const auto& [begin, end] : windows) {
            const core::Instant start = std::max(begin, now);
            if (start + request.timeToSend.value() <= end) {
                sendStart = start;
                placed = true;
                break;
            }
        }
    }
    if (!placed) {
        return core::makeError(core::ErrorCode::Infeasible,
            "no communication window has room for the message");
    }

    timeline.sendStart = sendStart;
    timeline.waitForWindow = core::Duration::fromSeconds(secondsBetween(now, sendStart));
    timeline.sentAt = sendStart + request.timeToSend.value();
    timeline.timeUntilSent = core::Duration::fromSeconds(secondsBetween(now, timeline.sentAt));

    timeline.waitingForResponse = request.responseNeeded ? request.expectedResponseTime
                                                        : core::Duration::zero();
    timeline.expectedResponseAt = timeline.sentAt + timeline.waitingForResponse.value();
    timeline.dependentCanProceedAt = timeline.expectedResponseAt + request.dependentActivityLeadTime.value();
    timeline.timeUntilDependentProceeds =
        core::Duration::fromSeconds(secondsBetween(now, timeline.dependentCanProceedAt));

    if (request.followUpRequired) {
        timeline.followUpAt = timeline.sentAt + request.followUpAfter.value();
    }

    if (request.responseDeadline) {
        const std::int64_t needed = timeline.waitingForResponse.value().count()
            + request.dependentActivityLeadTime.value().count();
        timeline.latestSendAt = *request.responseDeadline - std::chrono::seconds(needed);
        timeline.deadlineSlack = core::Duration::fromSeconds(
            secondsBetween(timeline.expectedResponseAt, *request.responseDeadline));
        timeline.deadlineAtRisk = timeline.deadlineSlack.value() < core::Duration::zero()
            || timeline.latestSendAt < now;
    }

    const double sendMinutes = std::max(1.0, request.timeToSend.minutes());
    timeline.priorityScore = static_cast<double>(rank(request.dependencyImportance))
        * static_cast<double>(rank(request.consequenceOfDelay)) / sendMinutes;

    const std::int64_t sendSeconds = request.timeToSend.value().count();
    const std::int64_t waitSeconds = timeline.waitingForResponse.value().count();
    const std::int64_t leadSeconds = request.dependentActivityLeadTime.value().count();
    timeline.rationale = "send takes " + std::to_string(sendSeconds) + "s, the reply is expected after "
        + std::to_string(waitSeconds) + "s, and the dependent activity can proceed "
        + std::to_string(leadSeconds) + "s after that";
    if (timeline.deadlineAtRisk) {
        timeline.rationale += "; the response deadline is at risk";
    }
    return timeline;
}

} // namespace equilorien::academics
