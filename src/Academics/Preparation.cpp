#include "Academics/Preparation.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace equilorien::academics {
namespace {

core::Error curveError(std::string message)
{
    return core::makeError(core::ErrorCode::Validation, std::move(message), "preparation curve");
}

double clampFraction(double value)
{
    return std::clamp(value, 0.0, 1.0);
}

double controlPointScore(const PreparationCurve& curve, double minutes)
{
    double previousMinutes = 0.0;
    double previousScore = curve.baseScore;
    for (const ControlPoint& point : curve.controlPoints) {
        if (minutes <= point.minutes) {
            const double span = point.minutes - previousMinutes;
            if (span <= 0.0) {
                return point.score;
            }
            const double fraction = (minutes - previousMinutes) / span;
            return previousScore + (point.score - previousScore) * fraction;
        }
        previousMinutes = point.minutes;
        previousScore = point.score;
    }
    return previousScore;
}

} // namespace

double scoreAt(const PreparationCurve& curve, double minutes)
{
    if (!(minutes > 0.0)) {
        return clampFraction(curve.baseScore);
    }
    double score = curve.baseScore;
    switch (curve.kind) {
    case CurveKind::Linear: {
        const double span = curve.minutesToMax > 0.0 ? curve.minutesToMax : 0.0;
        const double fraction = span > 0.0 ? std::min(1.0, minutes / span) : 1.0;
        score = curve.baseScore + (curve.maxScore - curve.baseScore) * fraction;
        break;
    }
    case CurveKind::DiminishingReturns: {
        const double tau = curve.diminishingTauMinutes > 0.0 ? curve.diminishingTauMinutes : 1.0;
        score = curve.baseScore + (curve.maxScore - curve.baseScore) * (1.0 - std::exp(-minutes / tau));
        break;
    }
    case CurveKind::ControlPoints:
        score = controlPointScore(curve, minutes);
        break;
    case CurveKind::Threshold: {
        const double threshold = std::max(0.0, curve.thresholdMinutes);
        if (minutes < threshold) {
            score = threshold > 0.0 ? curve.baseScore + (curve.thresholdPreScore - curve.baseScore) * minutes / threshold
                                   : curve.thresholdPreScore;
        } else if (minutes < curve.minutesToMax) {
            const double span = curve.minutesToMax - threshold;
            const double fraction = span > 0.0 ? (minutes - threshold) / span : 1.0;
            score = curve.thresholdPostScore + (curve.maxScore - curve.thresholdPostScore) * fraction;
        } else {
            score = curve.maxScore;
        }
        break;
    }
    }
    return clampFraction(score);
}

double marginalBenefit(const PreparationCurve& curve, double minutes, double deltaMinutes)
{
    if (!(deltaMinutes > 0.0)) {
        return 0.0;
    }
    return (scoreAt(curve, minutes + deltaMinutes) - scoreAt(curve, minutes)) / deltaMinutes;
}

core::Status validateCurve(const PreparationCurve& curve)
{
    if (curve.baseScore < 0.0 || curve.baseScore > 1.0 || curve.maxScore < 0.0 || curve.maxScore > 1.0) {
        return curveError("scores must be fractions within 0..1");
    }
    if (curve.maxScore < curve.baseScore) {
        return curveError("maximum score must not be below the base score");
    }
    if (!(curve.minutesToMax > 0.0)) {
        return curveError("minutes to maximum must be positive");
    }
    if (!(curve.diminishingTauMinutes > 0.0)) {
        return curveError("diminishing-returns time constant must be positive");
    }
    double previousMinutes = 0.0;
    double previousScore = curve.baseScore;
    for (const ControlPoint& point : curve.controlPoints) {
        if (!(point.minutes > previousMinutes)) {
            return curveError("control points must be strictly increasing in time");
        }
        if (point.score < previousScore) {
            return curveError("control points must be non-decreasing in score");
        }
        if (point.score < curve.baseScore || point.score > curve.maxScore) {
            return curveError("control point scores must lie between base and maximum");
        }
        previousMinutes = point.minutes;
        previousScore = point.score;
    }
    if (curve.kind == CurveKind::Threshold) {
        if (!(curve.thresholdMinutes > 0.0) || !(curve.thresholdMinutes < curve.minutesToMax)) {
            return curveError("threshold must be positive and below the time to maximum");
        }
        if (curve.thresholdPreScore < curve.baseScore || curve.thresholdPostScore < curve.thresholdPreScore
            || curve.thresholdPostScore > curve.maxScore) {
            return curveError("threshold scores must satisfy base <= pre <= post <= maximum");
        }
    }
    return {};
}

bool isMonotoneNonDecreasing(const PreparationCurve& curve, double upToMinutes, double step)
{
    if (!(step > 0.0) || !(upToMinutes > 0.0)) {
        return true;
    }
    double previous = scoreAt(curve, 0.0);
    for (double minutes = step; minutes <= upToMinutes + step; minutes += step) {
        const double current = scoreAt(curve, minutes);
        if (current + 1e-12 < previous) {
            return false;
        }
        previous = current;
    }
    return true;
}

ScoreRange uncertaintyAt(const CurveUncertainty& curves, double minutes)
{
    return ScoreRange{scoreAt(curves.low, minutes), scoreAt(curves.typical, minutes),
                      scoreAt(curves.high, minutes)};
}

core::Result<double> expectedAssessmentScore(const Assessment& assessment, const PreparationCurve& curve,
                                             double minutes)
{
    if (!assessment.maxScore.hasValue()) {
        return core::makeError(core::ErrorCode::NotFound, "assessment maximum score is unknown",
                               "preparation");
    }
    return scoreAt(curve, minutes) * assessment.maxScore.value();
}

} // namespace equilorien::academics
