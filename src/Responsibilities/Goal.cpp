#include "Responsibilities/Goal.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace equilorien::responsibilities {

double Goal::progressFraction() const
{
    if (targetValue <= 0.0) {
        return 1.0;
    }
    return std::clamp(currentValue / targetValue, 0.0, 1.0);
}

bool Goal::achieved() const
{
    return targetValue <= 0.0 || currentValue >= targetValue;
}

double aggregatedProgress(const Goal& goal,
                          const std::vector<std::pair<ResponsibilityId, double>>& contributions)
{
    std::map<ResponsibilityId, double> byId;
    for (const auto& [id, fraction] : contributions) {
        byId[id] = std::clamp(fraction, 0.0, 1.0);
    }
    const std::vector<ResponsibilityId>& relevant = goal.contributingResponsibilities;
    if (relevant.empty()) {
        if (byId.empty()) {
            return 0.0;
        }
        double total = 0.0;
        for (const auto& [id, fraction] : byId) {
            (void)id;
            total += fraction;
        }
        return total / static_cast<double>(byId.size());
    }
    double total = 0.0;
    for (const ResponsibilityId& id : relevant) {
        const auto it = byId.find(id);
        total += it == byId.end() ? 0.0 : it->second;
    }
    return total / static_cast<double>(relevant.size());
}

} // namespace equilorien::responsibilities
