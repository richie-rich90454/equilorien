#pragma once

#include "Explanations/Templates.h"
#include "Explanations/Trace.h"

#include <string>
#include <vector>

namespace equilorien::explanations {

struct Counterfactual {
    std::string alternative;
    std::string explanation;
    bool tie{false};
    bool nearestUseful{false};
};

// Explains why each recorded alternative was not selected. A tie-break is
// labeled as a tie; the nearest feasible alternative is marked when margins or
// feasibility allow it to be identified. No explanation is produced without a
// recorded comparative result.
[[nodiscard]] std::vector<Counterfactual> explainWhyNotSelected(
    const ExplanationTrace& trace,
    Translator translator = englishTranslator());

} // namespace equilorien::explanations
