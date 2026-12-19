#include "Explanations/Renderer.h"

#include <iomanip>
#include <sstream>
#include <utility>
#include <vector>

namespace equilorien::explanations {
namespace {

std::string formatNumber(double value)
{
    std::ostringstream stream;
    stream << std::setprecision(15) << value;
    return stream.str();
}

std::string unitSuffix(const std::string& unit)
{
    return unit.empty() ? std::string{} : " " + unit;
}

std::string joinLines(const std::vector<std::string>& lines)
{
    std::string text;
    for (const std::string& line : lines) {
        if (!text.empty()) {
            text += '\n';
        }
        text += line;
    }
    return text;
}

} // namespace

Renderer::Renderer(Translator translator) : translator_(std::move(translator))
{
}

std::string Renderer::line(const std::string& templateId, const Placeholders& placeholders) const
{
    return substitutePlaceholders(resolveTemplate(translator_, templateId), placeholders);
}

std::string Renderer::render(const ExplanationTrace& trace, ExplanationLevel level) const
{
    std::vector<std::string> lines;

    if (!trace.decisionId.empty()) {
        lines.push_back(line("explanation.title", {{"decision", trace.decisionId}}));
    }
    if (!trace.selectedAction.empty()) {
        lines.push_back(line("explanation.selected", {{"action", trace.selectedAction}}));
    }
    if (!trace.solutionStatus.empty() && level != ExplanationLevel::Mathematical) {
        lines.push_back(line("explanation.status", {{"status", trace.solutionStatus}}));
    }

    for (const ComparativeResult& comparison : trace.comparisons) {
        Placeholders arguments{
            {"chosen", comparison.chosen},
            {"alternative", comparison.alternative},
            {"result", comparison.result}};
        lines.push_back(line(
            isTie(comparison) ? "comparison.tie" : "comparison.substantive", arguments));
    }

    if (level == ExplanationLevel::Detailed || level == ExplanationLevel::Mathematical) {
        if (!trace.evidence.empty()) {
            lines.push_back(line("section.evidence", {}));
            for (const EvidenceItem& item : trace.evidence) {
                Placeholders arguments{
                    {"label", item.label},
                    {"value", item.value},
                    {"unit", unitSuffix(item.unit)}};
                if (item.source.empty()) {
                    lines.push_back(line("evidence.item.plain", arguments));
                } else {
                    arguments["source"] = item.source;
                    lines.push_back(line("evidence.item", arguments));
                }
            }
        }

        if (!trace.sensitivity.empty()) {
            lines.push_back(line("section.sensitivity", {}));
            for (const SensitivityNote& note : trace.sensitivity) {
                lines.push_back(line("sensitivity.item",
                    {{"input", note.input},
                        {"threshold", note.threshold},
                        {"effect", note.effect}}));
            }
        }

        if (!trace.limitations.empty()) {
            lines.push_back(line("section.limitations", {}));
            for (const Limitation& limitation : trace.limitations) {
                lines.push_back(
                    line("limitation.item", {{"description", limitation.description}}));
            }
        }
    }

    if (level == ExplanationLevel::Mathematical) {
        if (!trace.formulas.empty()) {
            lines.push_back(line("section.formulas", {}));
            for (const FormulaEvidence& formula : trace.formulas) {
                if (!formula.provenance.empty()) {
                    lines.push_back(line("formula.item",
                        {{"formula", formula.formula},
                            {"parameters", formula.parameters},
                            {"provenance", formula.provenance}}));
                } else if (!formula.parameters.empty()) {
                    lines.push_back(line("formula.item.parameters",
                        {{"formula", formula.formula}, {"parameters", formula.parameters}}));
                } else {
                    lines.push_back(line("formula.item.plain", {{"formula", formula.formula}}));
                }
            }
        }

        if (!trace.constraints.empty()) {
            lines.push_back(line("section.constraints", {}));
            for (const ConstraintEvidence& constraint : trace.constraints) {
                const std::string result = line(
                    constraint.satisfied ? "constraint.satisfied" : "constraint.violated", {});
                lines.push_back(line("constraint.item",
                    {{"name", constraint.name},
                        {"result", result},
                        {"detail", constraint.detail.empty()
                                ? std::string{}
                                : " (" + constraint.detail + ")"}}));
            }
        }

        if (trace.objective.has_value()) {
            lines.push_back(line("section.objective", {}));
            const ObjectiveEvidence& objective = *trace.objective;
            if (objective.value.has_value()) {
                lines.push_back(line("objective.item",
                    {{"expression", objective.expression},
                        {"value", formatNumber(*objective.value)},
                        {"unit", unitSuffix(objective.unit)}}));
            } else {
                lines.push_back(line("objective.item.unknown",
                    {{"expression", objective.expression},
                        {"unit", unitSuffix(objective.unit)}}));
            }
        }

        if (!trace.solutionStatus.empty()) {
            lines.push_back(line("section.solver", {}));
            lines.push_back(line("solver.item", {{"status", trace.solutionStatus}}));
        }
    }

    if (lines.empty()) {
        lines.push_back(line("explanation.empty", {}));
    }
    return joinLines(lines);
}

std::string renderExplanation(
    const ExplanationTrace& trace,
    ExplanationLevel level,
    Translator translator)
{
    return Renderer(std::move(translator)).render(trace, level);
}

} // namespace equilorien::explanations
