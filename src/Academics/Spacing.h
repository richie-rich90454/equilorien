#pragma once

#include "Core/Time.h"

#include <string>
#include <vector>

namespace equilorien::academics {

// A configurable retention/spacing model. These are user-declared parameters,
// not laws of memory: the defaults only encode a plausible shape.
struct RetentionModel {
    // Hours until retention falls to 1/e without review.
    double stabilityHours{24.0 * 7.0};
    // Each spaced review multiplies stability by at most this much.
    double spacingBenefit{0.6};
    // How many reviews the spacing benefit saturates after.
    int saturationReviews{4};

    // Fixed overhead per session and per switch between tasks.
    double sessionSetupMinutes{5.0};
    double switchingCostMinutes{3.0};
    // Session length with the best average efficiency; longer sessions are
    // possible but accumulate fatigue.
    double optimalSessionMinutes{40.0};
    double fatigueAfterMinutes{90.0};
    // Share of a session lost per minute beyond fatigueAfterMinutes.
    double fatigueRatePerMinute{0.005};
};

struct SessionBreakdown {
    double scheduledMinutes{0.0};
    double setupMinutes{0.0};
    double effectiveMinutes{0.0};
    double efficiency{0.0}; // effective / scheduled, 0..1
};

[[nodiscard]] SessionBreakdown analyzeSession(double scheduledMinutes, const RetentionModel& model);

// Retention after a delay since the last review, in [0, 1].
[[nodiscard]] double retentionAfter(double delayHours, const RetentionModel& model,
                                   int priorReviews = 0);

// Total effective learning from totalMinutes split into sessions with the
// given gaps (hours). Wider gaps earn more of the spacing benefit, with
// diminishing returns; setup costs are paid per session.
[[nodiscard]] double distributedLearning(double totalMinutes, int sessions,
                                        const std::vector<double>& gapHours,
                                        const RetentionModel& model);

struct SpacingComparison {
    double massedScore{0.0};
    double spacedScore{0.0};
    double ratio{0.0};
    // True only when the model happens to make them equal; never assumed.
    bool equivalent{false};
    std::string note;
};

// Compares one long session with the same total time split into sessions.
// Six 10-minute sessions are not assumed to equal one 60-minute session.
[[nodiscard]] SpacingComparison compareMassedVsSpaced(double totalMinutes, int sessions,
                                                     double gapHours, const RetentionModel& model);

struct WindowPlacement {
    core::Interval window;
    double usableMinutes{0.0};
    double sessionMinutes{0.0};
    double utility{0.0};
};

// Suggests where to place sessions of at most neededMinutes across the
// available windows. Windows are considered in chronological order; a window
// too short for a useful session is reported with a low utility rather than
// silently dropped.
[[nodiscard]] std::vector<WindowPlacement> placeSessions(const RetentionModel& model,
                                                        const std::vector<core::Interval>& available,
                                                        double neededMinutes,
                                                        int maxSessions = 0);

} // namespace equilorien::academics
