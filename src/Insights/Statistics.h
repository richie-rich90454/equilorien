#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace equilorien::insights::statistics {

// Small, dependency-free descriptive statistics used by the calibration
// analyses. Functions that are undefined for an input return NaN rather than
// inventing a value; confidence is never manufactured from an empty sample.
//
// All empty-input results are NaN; std::isnan documents the "not available"
// case to callers.

[[nodiscard]] double mean(const std::vector<double>& values);

// Bessel-corrected (n - 1). NaN for fewer than two values.
[[nodiscard]] double sampleStandardDeviation(const std::vector<double>& values);

[[nodiscard]] double median(std::vector<double> values);

// Linear interpolation between order statistics. p is clamped to [0, 1].
[[nodiscard]] double quantile(std::vector<double> values, double p);

// Median absolute deviation around the median: a robust spread measure.
[[nodiscard]] double medianAbsoluteDeviation(const std::vector<double>& values);

[[nodiscard]] double interquartileRange(const std::vector<double>& values);

// Weighted median; weights must be non-negative. NaN when no positive weight
// exists or the two vectors differ in size.
[[nodiscard]] double weightedMedian(const std::vector<double>& values, const std::vector<double>& weights);

// Pearson's r. nullopt when there are fewer than two points or either series
// has zero variance.
[[nodiscard]] std::optional<double> pearsonCorrelation(const std::vector<double>& xs, const std::vector<double>& ys);

// Ordinary least-squares slope of y on x. nullopt when x has zero variance.
[[nodiscard]] std::optional<double> linearSlope(const std::vector<double>& xs, const std::vector<double>& ys);

// Exponential recency weight: 0.5 ^ (age / half-life). A non-positive
// half-life means "no decay" and returns 1. Negative ages (future
// observations) are treated as fresh.
[[nodiscard]] double halfLifeWeight(double ageSeconds, double halfLifeSeconds);

} // namespace equilorien::insights::statistics
