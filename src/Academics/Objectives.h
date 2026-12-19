#pragma once

#include <cstddef>
#include <vector>

namespace equilorien::academics {

// Objectives are pure functions of grade vectors. They never invent
// probabilities for scenarios; a scenario is only the grades it declares.
enum class ObjectiveKind {
    MaximizeWeightedImprovement,
    ProtectThresholds,
    Balance,
    MaximizeMinimum
};

struct ObjectiveSpec {
    ObjectiveKind kind{ObjectiveKind::MaximizeWeightedImprovement};
    // Used by MaximizeWeightedImprovement; missing weights default to 1.
    std::vector<double> weights;
    // Used by ProtectThresholds, aligned with the grade vector.
    std::vector<double> targets;
};

// Sum of weight_i * (scenario_i - baseline_i).
[[nodiscard]] double weightedImprovement(const std::vector<double>& baseline,
                                         const std::vector<double>& scenario,
                                         const std::vector<double>& weights);

// Per-dimension expected shortfall max(0, target - grade).
[[nodiscard]] std::vector<double> thresholdShortfall(const std::vector<double>& grades,
                                                    const std::vector<double>& targets);
[[nodiscard]] double totalShortfall(const std::vector<double>& grades, const std::vector<double>& targets);

// Higher is better for every objective.
[[nodiscard]] double evaluateObjective(const ObjectiveSpec& spec, const std::vector<double>& baseline,
                                       const std::vector<double>& scenario);

// Lexicographic comparison: the first dimension where the vectors differ
// decides, in the given priority order.
[[nodiscard]] std::vector<double> lexicographicKey(const std::vector<double>& grades,
                                                   const std::vector<std::size_t>& priorityOrder);
[[nodiscard]] bool lexicographicallyBetter(const std::vector<double>& candidate,
                                           const std::vector<double>& incumbent,
                                           const std::vector<std::size_t>& priorityOrder);

// Balance rewards grades that are close together; it returns the negated
// population standard deviation, so higher is better.
[[nodiscard]] double balanceScore(const std::vector<double>& grades);

// The worst grade in the vector, or 0 for an empty vector.
[[nodiscard]] double maximin(const std::vector<double>& grades);

} // namespace equilorien::academics
