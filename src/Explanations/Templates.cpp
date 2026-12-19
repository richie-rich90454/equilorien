#include "Explanations/Templates.h"

namespace equilorien::explanations {
namespace {

const std::map<std::string, std::string>& templates()
{
    static const std::map<std::string, std::string> table{
        {"explanation.title", "Explanation for {decision}"},
        {"explanation.selected", "Selected: {action}"},
        {"explanation.status", "Solution status: {status}"},
        {"explanation.empty", "No explanation evidence was recorded for this decision."},

        {"comparison.substantive", "Not selected: {alternative}. {result} (chosen: {chosen})"},
        {"comparison.tie",
            "Not selected: {alternative}. This is a tie-break, not a substantive advantage "
            "({result})."},

        {"section.evidence", "Evidence"},
        {"evidence.item", "- {label}: {value}{unit} (source: {source})"},
        {"evidence.item.plain", "- {label}: {value}{unit}"},

        {"section.sensitivity", "Sensitivity"},
        {"sensitivity.item", "- If {input} reaches {threshold}: {effect}"},

        {"section.limitations", "Limitations"},
        {"limitation.item", "- {description}"},

        {"section.formulas", "Formulas"},
        {"formula.item", "- {formula} (parameters: {parameters}; provenance: {provenance})"},
        {"formula.item.parameters", "- {formula} (parameters: {parameters})"},
        {"formula.item.plain", "- {formula}"},

        {"section.constraints", "Constraints"},
        {"constraint.item", "- {name}: {result}{detail}"},
        {"constraint.satisfied", "satisfied"},
        {"constraint.violated", "violated"},

        {"section.objective", "Objective"},
        {"objective.item", "- {expression} = {value}{unit}"},
        {"objective.item.unknown", "- {expression} = unknown{unit}"},

        {"section.solver", "Solver"},
        {"solver.item", "- Status: {status}"},

        {"counterfactual.substantive", "Not selected: {alternative}. {result}."},
        {"counterfactual.tie",
            "Not selected: {alternative}. This is a tie-break, not a substantive advantage "
            "({result})."},
        {"counterfactual.nearest", "This is the nearest recorded feasible alternative."},
    };
    return table;
}

} // namespace

std::string englishTemplate(const std::string& templateId)
{
    const auto found = templates().find(templateId);
    return found == templates().end() ? std::string{} : found->second;
}

Translator englishTranslator()
{
    return [](const std::string& templateId) { return englishTemplate(templateId); };
}

std::string substitutePlaceholders(const std::string& text, const Placeholders& placeholders)
{
    std::string result;
    std::size_t position = 0;
    while (position < text.size()) {
        const std::size_t open = text.find('{', position);
        if (open == std::string::npos) {
            result.append(text, position, std::string::npos);
            break;
        }
        const std::size_t close = text.find('}', open + 1);
        if (close == std::string::npos) {
            result.append(text, position, std::string::npos);
            break;
        }
        result.append(text, position, open - position);
        const std::string name = text.substr(open + 1, close - open - 1);
        const auto placeholder = placeholders.find(name);
        if (placeholder == placeholders.end()) {
            result.append(text, open, close - open + 1);
        } else {
            result += placeholder->second;
        }
        position = close + 1;
    }
    return result;
}

std::string resolveTemplate(const Translator& translator, const std::string& templateId)
{
    if (translator) {
        std::string translated = translator(templateId);
        if (!translated.empty()) {
            return translated;
        }
    }
    return englishTemplate(templateId);
}

} // namespace equilorien::explanations
