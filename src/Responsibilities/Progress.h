#pragma once

#include "Responsibilities/Responsibility.h"

namespace equilorien::responsibilities {

// Value of partial completion. Below the threshold value grows linearly with
// the completed fraction, so 85% and 95% stay close. Crossing the threshold
// adds thresholdBonus exactly once, which is what makes the last part of a
// deliverable disproportionately valuable. The result is capped at 1.
struct CompletionCurve {
    double threshold{1.0};
    double thresholdBonus{0.0};
};

[[nodiscard]] double clampFraction(double fraction);
[[nodiscard]] bool reachedThreshold(double fraction, const CompletionCurve& curve);
[[nodiscard]] double completionValue(double fraction, const CompletionCurve& curve);
[[nodiscard]] double completionValue(double fraction, double threshold, double thresholdBonus);
// Signed difference of value between two completion levels.
[[nodiscard]] double marginalCompletionValue(double from, double to, const CompletionCurve& curve);
// Builds the persisted progress snapshot, deriving the threshold flag.
[[nodiscard]] Progress makeProgress(double fraction, const CompletionCurve& curve);
[[nodiscard]] Progress makeProgress(double fraction, double threshold);

} // namespace equilorien::responsibilities
