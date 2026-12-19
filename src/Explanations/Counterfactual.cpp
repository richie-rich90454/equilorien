#include "Explanations/Counterfactual.h"

#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace equilorien::explanations {

std::vector<Counterfactual> explainWhyNotSelected(
    const ExplanationTrace& trace,
    Translator translator)
{
    std::vector<Counterfactual> explanations;
    if (trace.comparisons.empty()) {
        return explanations;
    }

    const auto resolve = [&translator](
                             const std::string& templateId,
                             const Placeholders& placeholders) {
        return substitutePlaceholders(resolveTemplate(translator, templateId), placeholders);
    };

    std::optional<std::size_t> nearest;
    double bestDistance = std::numeric_limits<double>::infinity();
    const auto consider = [&](bool allowTie) {
        for (std::size_t index = 0; index < trace.comparisons.size(); ++index) {
            const ComparativeResult& comparison = trace.comparisons[index];
            if (!comparison.feasible) {
                continue;
            }
            const bool tie = isTie(comparison);
            if (tie && !allowTie) {
                continue;
            }
            const double distance =
                comparison.margin.has_value() ? std::abs(*comparison.margin)
                                              : std::numeric_limits<double>::infinity();
            if (!nearest.has_value() || distance < bestDistance) {
                nearest = index;
                bestDistance = distance;
            }
        }
    };
    consider(false);

    for (std::size_t index = 0; index < trace.comparisons.size(); ++index) {
        const ComparativeResult& comparison = trace.comparisons[index];
        const bool tie = isTie(comparison);
        std::string explanation = tie
            ? resolve("counterfactual.tie",
                  {{"alternative", comparison.alternative}, {"result", comparison.result}})
            : resolve("counterfactual.substantive",
                  {{"alternative", comparison.alternative}, {"result", comparison.result}});

        const bool isNearest = nearest.has_value() && *nearest == index;
        if (isNearest) {
            explanation += " " + resolve("counterfactual.nearest", {});
        }

        explanations.push_back(Counterfactual{
            comparison.alternative, std::move(explanation), tie, isNearest});
    }

    return explanations;
}

} // namespace equilorien::explanations
