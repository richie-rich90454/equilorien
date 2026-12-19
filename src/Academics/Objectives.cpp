#include "Academics/Objectives.h"

#include <algorithm>
#include <cmath>

namespace equilorien::academics {
namespace {

double weightAt(const std::vector<double>& weights, std::size_t index)
{
    return index < weights.size() ? weights[index] : 1.0;
}

double targetAt(const std::vector<double>& targets, std::size_t index)
{
    return index < targets.size() ? targets[index] : 0.0;
}

} // namespace

double weightedImprovement(const std::vector<double>& baseline, const std::vector<double>& scenario,
                           const std::vector<double>& weights)
{
    const std::size_t size = std::min(baseline.size(), scenario.size());
    double total = 0.0;
    for (std::size_t i = 0; i < size; ++i) {
        total += weightAt(weights, i) * (scenario[i] - baseline[i]);
    }
    return total;
}

std::vector<double> thresholdShortfall(const std::vector<double>& grades, const std::vector<double>& targets)
{
    std::vector<double> shortfall;
    shortfall.reserve(grades.size());
    for (std::size_t i = 0; i < grades.size(); ++i) {
        shortfall.push_back(std::max(0.0, targetAt(targets, i) - grades[i]));
    }
    return shortfall;
}

double totalShortfall(const std::vector<double>& grades, const std::vector<double>& targets)
{
    const std::vector<double> shortfall = thresholdShortfall(grades, targets);
    double total = 0.0;
    for (const double value : shortfall) {
        total += value;
    }
    return total;
}

double evaluateObjective(const ObjectiveSpec& spec, const std::vector<double>& baseline,
                         const std::vector<double>& scenario)
{
    switch (spec.kind) {
    case ObjectiveKind::MaximizeWeightedImprovement:
        return weightedImprovement(baseline, scenario, spec.weights);
    case ObjectiveKind::ProtectThresholds:
        return -totalShortfall(scenario, spec.targets);
    case ObjectiveKind::Balance:
        return balanceScore(scenario);
    case ObjectiveKind::MaximizeMinimum:
        return maximin(scenario);
    }
    return 0.0;
}

std::vector<double> lexicographicKey(const std::vector<double>& grades,
                                      const std::vector<std::size_t>& priorityOrder)
{
    std::vector<double> key;
    key.reserve(grades.size());
    for (const std::size_t index : priorityOrder) {
        if (index < grades.size()) {
            key.push_back(grades[index]);
        }
    }
    for (std::size_t index = 0; index < grades.size(); ++index) {
        if (std::find(priorityOrder.begin(), priorityOrder.end(), index) == priorityOrder.end()) {
            key.push_back(grades[index]);
        }
    }
    return key;
}

bool lexicographicallyBetter(const std::vector<double>& candidate, const std::vector<double>& incumbent,
                             const std::vector<std::size_t>& priorityOrder)
{
    const std::vector<double> candidateKey = lexicographicKey(candidate, priorityOrder);
    const std::vector<double> incumbentKey = lexicographicKey(incumbent, priorityOrder);
    const std::size_t size = std::min(candidateKey.size(), incumbentKey.size());
    for (std::size_t i = 0; i < size; ++i) {
        if (candidateKey[i] > incumbentKey[i] + 1e-12) {
            return true;
        }
        if (candidateKey[i] < incumbentKey[i] - 1e-12) {
            return false;
        }
    }
    return candidateKey.size() > incumbentKey.size();
}

double balanceScore(const std::vector<double>& grades)
{
    if (grades.empty()) {
        return 0.0;
    }
    double mean = 0.0;
    for (const double grade : grades) {
        mean += grade;
    }
    mean /= static_cast<double>(grades.size());
    double variance = 0.0;
    for (const double grade : grades) {
        variance += (grade - mean) * (grade - mean);
    }
    variance /= static_cast<double>(grades.size());
    return -std::sqrt(variance);
}

double maximin(const std::vector<double>& grades)
{
    if (grades.empty()) {
        return 0.0;
    }
    return *std::min_element(grades.begin(), grades.end());
}

} // namespace equilorien::academics
