#include "Scenarios/Comparison.h"

#include <utility>

namespace equilorien::scenarios {

std::vector<DimensionComparison> compareScenarios(
    const std::vector<std::string>& declaredDimensions,
    const std::vector<ScenarioProfile>& profiles)
{
    std::vector<DimensionComparison> comparisons;
    if (profiles.size() < 2) {
        return comparisons;
    }

    for (const std::string& dimension : declaredDimensions) {
        DimensionComparison comparison;
        comparison.dimension = dimension;

        for (const ScenarioProfile& profile : profiles) {
            const auto value = profile.dimensions.find(dimension);
            comparison.values.push_back(DimensionValue{
                profile.scenarioId,
                value == profile.dimensions.end() ? Value::absent() : value->second});
        }

        const Value& reference = comparison.values.front().value;
        const bool differs = [&] {
            for (std::size_t i = 1; i < comparison.values.size(); ++i) {
                if (!(comparison.values[i].value == reference)) {
                    return true;
                }
            }
            return false;
        }();
        if (!differs) {
            continue;
        }

        for (std::size_t i = 1; i < comparison.values.size(); ++i) {
            if (!(comparison.values[i].value == reference)) {
                comparison.distinguishingScenarioIds.push_back(comparison.values[i].scenarioId);
            }
        }
        comparisons.push_back(std::move(comparison));
    }

    return comparisons;
}

} // namespace equilorien::scenarios
