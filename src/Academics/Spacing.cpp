#include "Academics/Spacing.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {
namespace {

double spacingMultiplier(int priorReviews, const RetentionModel& model)
{
    if (model.saturationReviews <= 0 || model.spacingBenefit <= 0.0) {
        return 1.0;
    }
    const int reviews = std::min(priorReviews, model.saturationReviews);
    return 1.0 + model.spacingBenefit * static_cast<double>(reviews)
        / static_cast<double>(model.saturationReviews);
}

double gapFactor(double gapHours, const RetentionModel& model)
{
    if (model.stabilityHours <= 0.0 || gapHours <= 0.0) {
        return 0.0;
    }
    return 1.0 - std::exp(-gapHours / model.stabilityHours);
}

} // namespace

SessionBreakdown analyzeSession(double scheduledMinutes, const RetentionModel& model)
{
    SessionBreakdown breakdown;
    breakdown.scheduledMinutes = std::max(0.0, scheduledMinutes);
    if (breakdown.scheduledMinutes <= 0.0) {
        return breakdown;
    }
    breakdown.setupMinutes = std::min(model.sessionSetupMinutes, breakdown.scheduledMinutes);
    const double usable = breakdown.scheduledMinutes - breakdown.setupMinutes;

    double efficiency = 1.0;
    if (model.optimalSessionMinutes > 0.0 && usable > model.optimalSessionMinutes) {
        // Average efficiency falls as a session gets longer than the length
        // with the best average return.
        efficiency *= std::sqrt(model.optimalSessionMinutes / usable);
    }
    if (usable > model.fatigueAfterMinutes && model.fatigueRatePerMinute > 0.0) {
        efficiency *= std::max(0.0,
            1.0 - model.fatigueRatePerMinute * (usable - model.fatigueAfterMinutes));
    }
    breakdown.effectiveMinutes = usable * efficiency;
    breakdown.efficiency = breakdown.effectiveMinutes / breakdown.scheduledMinutes;
    return breakdown;
}

double retentionAfter(double delayHours, const RetentionModel& model, int priorReviews)
{
    if (delayHours <= 0.0) {
        return 1.0;
    }
    const double stability = model.stabilityHours * spacingMultiplier(priorReviews, model);
    if (stability <= 0.0) {
        return 0.0;
    }
    return std::clamp(std::exp(-delayHours / stability), 0.0, 1.0);
}

double distributedLearning(double totalMinutes, int sessions, const std::vector<double>& gapHours,
                           const RetentionModel& model)
{
    if (sessions <= 0 || totalMinutes <= 0.0) {
        return 0.0;
    }
    const double sessionMinutes = totalMinutes / static_cast<double>(sessions);
    const double perSession = analyzeSession(sessionMinutes, model).effectiveMinutes;

    double score = 0.0;
    for (int i = 0; i < sessions; ++i) {
        const double gap = gapHours.empty()
            ? 0.0
            : gapHours[std::min<std::size_t>(static_cast<std::size_t>(i), gapHours.size() - 1)];
        const double spacing = i == 0
            ? 1.0
            : 1.0 + (spacingMultiplier(i, model) - 1.0) * gapFactor(gap, model);
        const double switching = i == 0 ? 0.0 : model.switchingCostMinutes;
        score += std::max(0.0, perSession - switching) * spacing;
    }
    return score;
}

SpacingComparison compareMassedVsSpaced(double totalMinutes, int sessions, double gapHours,
                                        const RetentionModel& model)
{
    SpacingComparison comparison;
    comparison.massedScore = analyzeSession(totalMinutes, model).effectiveMinutes;
    const std::vector<double> gaps(static_cast<std::size_t>(std::max(1, sessions)), gapHours);
    comparison.spacedScore = distributedLearning(totalMinutes, sessions, gaps, model);
    if (comparison.massedScore > 0.0) {
        comparison.ratio = comparison.spacedScore / comparison.massedScore;
    }
    comparison.equivalent = std::fabs(comparison.ratio - 1.0) < 1e-9;
    comparison.note = comparison.equivalent
        ? "the configured model happens to make the two arrangements equivalent"
        : "not equivalent under the configured model: spaced/massed = "
            + std::to_string(comparison.ratio);
    return comparison;
}

std::vector<WindowPlacement> placeSessions(const RetentionModel& model,
                                           const std::vector<core::Interval>& available,
                                           double neededMinutes, int maxSessions)
{
    std::vector<core::Interval> windows;
    windows.reserve(available.size());
    for (const core::Interval& window : available) {
        if (!window.isEmpty()) {
            windows.push_back(window);
        }
    }
    std::sort(windows.begin(), windows.end(),
        [](const core::Interval& a, const core::Interval& b) { return a.begin() < b.begin(); });

    std::vector<WindowPlacement> placements;
    double remaining = std::max(0.0, neededMinutes);
    std::optional<core::Instant> previousEnd;
    for (const core::Interval& window : windows) {
        if (remaining <= 0.0 || (maxSessions > 0 && static_cast<int>(placements.size()) >= maxSessions)) {
            break;
        }
        const double usable = window.isUnbounded() ? remaining : window.duration().minutes();
        if (usable <= 0.0) {
            continue;
        }
        WindowPlacement placement;
        placement.window = window;
        placement.usableMinutes = usable;
        placement.sessionMinutes = std::min(remaining, usable);
        const SessionBreakdown breakdown = analyzeSession(placement.sessionMinutes, model);
        double spacing = 1.0;
        if (previousEnd) {
            const double gapHours = std::chrono::duration_cast<std::chrono::minutes>(
                window.begin() - *previousEnd).count() / 60.0;
            spacing = 1.0 + (spacingMultiplier(static_cast<int>(placements.size()), model) - 1.0)
                * gapFactor(gapHours, model);
        }
        const double scheduled = std::max(1.0, placement.sessionMinutes);
        placement.utility = breakdown.effectiveMinutes * spacing / scheduled;
        remaining -= placement.sessionMinutes;
        previousEnd = window.end();
        placements.push_back(std::move(placement));
    }
    return placements;
}

} // namespace equilorien::academics
