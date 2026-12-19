#pragma once

#include "Academics/Entities.h"
#include "Core/Result.h"

#include <vector>

namespace equilorien::academics {

// Preparation-benefit curves are user-declared models of how studying time
// maps to score. They are not laws of learning; each family only encodes a
// shape assumption.
enum class CurveKind {
    Linear,
    DiminishingReturns,
    ControlPoints,
    Threshold
};

struct ControlPoint {
    double minutes{0.0};
    // Score fraction in 0..1.
    double score{0.0};
};

struct PreparationCurve {
    CurveKind kind{CurveKind::Linear};
    // Score fraction with no preparation and the best achievable fraction.
    double baseScore{0.0};
    double maxScore{1.0};
    // Time to reach maxScore for linear and threshold curves.
    double minutesToMax{120.0};
    // Time constant of the exponential diminishing-returns curve.
    double diminishingTauMinutes{60.0};
    std::vector<ControlPoint> controlPoints;
    // Threshold curve: slow progress, a jump at the threshold, then progress.
    double thresholdMinutes{60.0};
    double thresholdPreScore{0.4};
    double thresholdPostScore{0.7};
};

// Score fraction at the given preparation time (0..1, clamped to the curve).
[[nodiscard]] double scoreAt(const PreparationCurve& curve, double minutes);

// Average gain per minute over [minutes, minutes + deltaMinutes]. The average
// is used rather than the derivative so a threshold jump inside the interval
// is visible.
[[nodiscard]] double marginalBenefit(const PreparationCurve& curve, double minutes, double deltaMinutes);

// Rejects out-of-range parameters, unsorted control points and
// non-monotone ones.
[[nodiscard]] core::Status validateCurve(const PreparationCurve& curve);

// Samples the curve and checks non-decreasing scores. A curve can be valid
// yet non-monotone only for Threshold curves, where the jump is intentional.
[[nodiscard]] bool isMonotoneNonDecreasing(const PreparationCurve& curve, double upToMinutes, double step = 1.0);

struct CurveUncertainty {
    PreparationCurve low;
    PreparationCurve typical;
    PreparationCurve high;
};

struct ScoreRange {
    double low{0.0};
    double typical{0.0};
    double high{0.0};
};

[[nodiscard]] ScoreRange uncertaintyAt(const CurveUncertainty& curves, double minutes);

// Curve fraction times the assessment's maximum score. Fails when the
// maximum score is unknown.
[[nodiscard]] core::Result<double> expectedAssessmentScore(const Assessment& assessment,
                                                           const PreparationCurve& curve, double minutes);

} // namespace equilorien::academics
