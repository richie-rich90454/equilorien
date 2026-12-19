#include "Responsibilities/Progress.h"

namespace equilorien::responsibilities {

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

bool reachedThreshold(double fraction, const CompletionCurve& curve)
{
    // Small tolerance so that 0.9 reached through accumulated floating point
    // arithmetic still counts.
    return fraction + 1e-9 >= curve.threshold;
}

double completionValue(double fraction, const CompletionCurve& curve)
{
    const double bounded = clampFraction(fraction);
    double value = bounded;
    if (reachedThreshold(bounded, curve)) {
        value += curve.thresholdBonus;
    }
    return value > 1.0 ? 1.0 : value;
}

double completionValue(double fraction, double threshold, double thresholdBonus)
{
    return completionValue(fraction, CompletionCurve{threshold, thresholdBonus});
}

double marginalCompletionValue(double from, double to, const CompletionCurve& curve)
{
    return completionValue(to, curve) - completionValue(from, curve);
}

Progress makeProgress(double fraction, const CompletionCurve& curve)
{
    Progress progress;
    progress.fraction = clampFraction(fraction);
    progress.reachedCompletionThreshold = reachedThreshold(progress.fraction, curve);
    return progress;
}

Progress makeProgress(double fraction, double threshold)
{
    return makeProgress(fraction, CompletionCurve{threshold, 0.0});
}

} // namespace equilorien::responsibilities
