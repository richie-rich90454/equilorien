#include "Projects/Milestone.h"

#include <cmath>

namespace equilorien::projects {
namespace {

double clampFraction(double fraction)
{
    if (fraction < 0.0) {
        return 0.0;
    }
    if (fraction > 1.0) {
        return 1.0;
    }
    return fraction;
}

} // namespace

double milestoneUtility(double fraction, const MilestoneCurve& curve)
{
    const double bounded = clampFraction(fraction);
    double value = 0.0;
    if (bounded + 1e-9 >= curve.threshold) {
        value = bounded + curve.thresholdBonus;
    } else {
        value = curve.preThresholdScale * std::pow(bounded, curve.exponent);
    }
    return value > 1.0 ? 1.0 : value;
}

double marginalMilestoneUtility(double from, double to, const MilestoneCurve& curve)
{
    return milestoneUtility(to, curve) - milestoneUtility(from, curve);
}

bool milestoneThresholdReached(double fraction, const MilestoneCurve& curve)
{
    return clampFraction(fraction) + 1e-9 >= curve.threshold;
}

} // namespace equilorien::projects
