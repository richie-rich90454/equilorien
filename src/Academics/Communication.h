#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

// A communication responsibility. Sending, waiting for the reply and the
// dependent activity proceeding are three different durations and are kept
// apart everywhere.
struct CommunicationRequest {
    std::string id;
    std::string recipient;
    std::string purpose;

    core::Duration timeToSend;
    // When the reply is needed, not when the message should be sent.
    std::optional<core::Instant> responseDeadline;
    core::Duration expectedResponseTime;
    // Time needed after the reply before the dependent activity can proceed.
    core::Duration dependentActivityLeadTime;

    core::Ordinal dependencyImportance{core::Ordinal::Medium};
    core::Ordinal consequenceOfDelay{core::Ordinal::Medium};

    bool followUpRequired{false};
    core::Duration followUpAfter;
    core::Duration followUpTime;

    bool responseNeeded{true};
    // Windows in which sending is possible (office hours, time zones).
    std::vector<core::Interval> communicationWindows;
};

struct CommunicationTimeline {
    // When sending can begin, and when it finishes.
    core::Instant sendStart;
    core::Instant sentAt;
    // Time to reach sentAt from now, including waiting for a window.
    core::Duration timeUntilSent;
    core::Duration waitForWindow;
    // From the sent time to the expected reply.
    core::Duration waitingForResponse;
    core::Instant expectedResponseAt;
    // Earliest time the dependent activity can proceed.
    core::Instant dependentCanProceedAt;
    core::Duration timeUntilDependentProceeds;

    std::optional<core::Instant> followUpAt;
    std::optional<core::Instant> latestSendAt;
    std::optional<core::Duration> deadlineSlack;
    bool deadlineAtRisk{false};
    // Importance times consequence; a comparable ordinal priority, not a time.
    double priorityScore{0.0};
    std::string rationale;
};

// Places the message in the first feasible communication window, distinguishes
// send time from waiting time, and reports when the dependent activity can
// actually proceed. A response deadline is a constraint on the reply, so the
// latest send time is derived from it rather than from the send duration.
[[nodiscard]] core::Result<CommunicationTimeline> planCommunication(const CommunicationRequest& request,
                                                                   core::Instant now);

} // namespace equilorien::academics
