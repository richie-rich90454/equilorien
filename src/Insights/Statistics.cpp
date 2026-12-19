#include "Insights/Statistics.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace equilorien::insights::statistics {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

} // namespace

double mean(const std::vector<double>& values)
{
    if (values.empty()) {
        return kNaN;
    }
    const double total = std::accumulate(values.begin(), values.end(), 0.0);
    return total / static_cast<double>(values.size());
}

double sampleStandardDeviation(const std::vector<double>& values)
{
    if (values.size() < 2) {
        return kNaN;
    }
    const double average = mean(values);
    double sumOfSquares = 0.0;
    for (const double value : values) {
        const double deviation = value - average;
        sumOfSquares += deviation * deviation;
    }
    return std::sqrt(sumOfSquares / static_cast<double>(values.size() - 1));
}

double median(std::vector<double> values)
{
    if (values.empty()) {
        return kNaN;
    }
    std::sort(values.begin(), values.end());
    const std::size_t size = values.size();
    if (size % 2 == 1) {
        return values[size / 2];
    }
    return 0.5 * (values[size / 2 - 1] + values[size / 2]);
}

double quantile(std::vector<double> values, double p)
{
    if (values.empty()) {
        return kNaN;
    }
    std::sort(values.begin(), values.end());
    const double position = std::clamp(p, 0.0, 1.0) * static_cast<double>(values.size() - 1);
    const auto lower = static_cast<std::size_t>(std::floor(position));
    const auto upper = static_cast<std::size_t>(std::ceil(position));
    if (lower == upper) {
        return values[lower];
    }
    const double fraction = position - static_cast<double>(lower);
    return values[lower] * (1.0 - fraction) + values[upper] * fraction;
}

double medianAbsoluteDeviation(const std::vector<double>& values)
{
    if (values.empty()) {
        return kNaN;
    }
    const double center = median(values);
    std::vector<double> deviations;
    deviations.reserve(values.size());
    for (const double value : values) {
        deviations.push_back(std::fabs(value - center));
    }
    return median(std::move(deviations));
}

double interquartileRange(const std::vector<double>& values)
{
    if (values.empty()) {
        return kNaN;
    }
    return quantile(values, 0.75) - quantile(values, 0.25);
}

double weightedMedian(const std::vector<double>& values, const std::vector<double>& weights)
{
    if (values.empty() || values.size() != weights.size()) {
        return kNaN;
    }
    std::vector<std::pair<double, double>> pairs;
    pairs.reserve(values.size());
    double totalWeight = 0.0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (weights[i] > 0.0) {
            pairs.emplace_back(values[i], weights[i]);
            totalWeight += weights[i];
        }
    }
    if (pairs.empty() || totalWeight <= 0.0) {
        return kNaN;
    }
    std::sort(pairs.begin(), pairs.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const double half = totalWeight / 2.0;
    double cumulative = 0.0;
    for (const auto& [value, weight] : pairs) {
        cumulative += weight;
        if (cumulative >= half) {
            return value;
        }
    }
    return pairs.back().first;
}

std::optional<double> pearsonCorrelation(const std::vector<double>& xs, const std::vector<double>& ys)
{
    if (xs.size() != ys.size() || xs.size() < 2) {
        return std::nullopt;
    }
    const double meanX = mean(xs);
    const double meanY = mean(ys);
    double covariance = 0.0;
    double varianceX = 0.0;
    double varianceY = 0.0;
    for (std::size_t i = 0; i < xs.size(); ++i) {
        const double dx = xs[i] - meanX;
        const double dy = ys[i] - meanY;
        covariance += dx * dy;
        varianceX += dx * dx;
        varianceY += dy * dy;
    }
    if (varianceX <= 0.0 || varianceY <= 0.0) {
        return std::nullopt;
    }
    return covariance / std::sqrt(varianceX * varianceY);
}

std::optional<double> linearSlope(const std::vector<double>& xs, const std::vector<double>& ys)
{
    if (xs.size() != ys.size() || xs.size() < 2) {
        return std::nullopt;
    }
    const double meanX = mean(xs);
    const double meanY = mean(ys);
    double covariance = 0.0;
    double varianceX = 0.0;
    for (std::size_t i = 0; i < xs.size(); ++i) {
        const double dx = xs[i] - meanX;
        covariance += dx * (ys[i] - meanY);
        varianceX += dx * dx;
    }
    if (varianceX <= 0.0) {
        return std::nullopt;
    }
    return covariance / varianceX;
}

double halfLifeWeight(double ageSeconds, double halfLifeSeconds)
{
    if (!(halfLifeSeconds > 0.0)) {
        return 1.0;
    }
    const double age = ageSeconds < 0.0 ? 0.0 : ageSeconds;
    return std::pow(0.5, age / halfLifeSeconds);
}

} // namespace equilorien::insights::statistics
