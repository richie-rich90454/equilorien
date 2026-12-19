#pragma once

namespace equilorien::projects {

// Value of milestone completion. Below the threshold the value is scaled down,
// because a half-finished artifact may be unusable; at the threshold the
// artifact becomes deployable and the bonus applies once. exponent shapes the
// pre-threshold curve (2 = convex, 0.5 = concave).
struct MilestoneCurve {
    double threshold{1.0};
    double preThresholdScale{1.0};
    double thresholdBonus{0.0};
    double exponent{1.0};
};

[[nodiscard]] double milestoneUtility(double fraction, const MilestoneCurve& curve);
[[nodiscard]] double marginalMilestoneUtility(double from, double to, const MilestoneCurve& curve);
[[nodiscard]] bool milestoneThresholdReached(double fraction, const MilestoneCurve& curve);

} // namespace equilorien::projects
