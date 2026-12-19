#pragma once

#include "Scenarios/Value.h"

#include <map>
#include <string>
#include <vector>

namespace equilorien::scenarios {

// A scenario evaluated on the dimensions the caller declared. Dimensions that
// are absent from the map are treated as absent values, never as zero.
struct ScenarioProfile {
    std::string scenarioId;
    std::map<std::string, Value> dimensions;
};

struct DimensionValue {
    std::string scenarioId;
    Value value;
};

struct DimensionComparison {
    std::string dimension;
    std::vector<DimensionValue> values;
    // Scenario ids whose value differs from the first profile's value.
    std::vector<std::string> distinguishingScenarioIds;
};

// Compares two or more profiles across declared dimensions. Only dimensions
// whose values actually differ are reported; no score or ranking is invented.
[[nodiscard]] std::vector<DimensionComparison> compareScenarios(
    const std::vector<std::string>& declaredDimensions,
    const std::vector<ScenarioProfile>& profiles);

} // namespace equilorien::scenarios
