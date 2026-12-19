#pragma once

#include <optional>
#include <string>
#include <vector>

namespace equilorien::explanations {

enum class ExplanationLevel {
    Concise,
    Detailed,
    Mathematical
};

// A single piece of evidence taken from an actual computation.
struct EvidenceItem {
    std::string label;
    std::string value;
    std::string source;   // "user", "derived", "model assumption", ...
    std::string unit;
};

struct ComparativeResult {
    std::string chosen;
    std::string alternative;
    std::string result;
    bool substantive{true};
    bool feasible{true};
    // Chosen score minus alternative score, when a score exists. Zero means a
    // genuine tie, never a hidden advantage.
    std::optional<double> margin;
};

// Mathematical-level evidence. Every field is optional in practice: an empty
// value is simply not rendered.
struct FormulaEvidence {
    std::string formula;
    std::string parameters;
    std::string provenance;
};

struct ConstraintEvidence {
    std::string name;
    bool satisfied{true};
    std::string detail;
};

struct ObjectiveEvidence {
    std::string expression;
    std::optional<double> value;
    std::string unit;
};

struct SensitivityNote {
    std::string input;
    std::string threshold;
    std::string effect;
};

struct Limitation {
    std::string description;
};

// A comparison is a tie when it was explicitly marked non-substantive or when a
// recorded margin is exactly zero. Ties are never presented as advantages.
[[nodiscard]] inline bool isTie(const ComparativeResult& comparison) noexcept
{
    return !comparison.substantive
        || (comparison.margin.has_value() && *comparison.margin == 0.0);
}

// Explanations are generated from this record. They are never invented after
// the decision has already been made.
struct ExplanationTrace {
    std::string decisionId;
    std::string selectedAction;
    std::vector<EvidenceItem> evidence;
    std::vector<ComparativeResult> comparisons;
    std::vector<SensitivityNote> sensitivity;
    std::vector<Limitation> limitations;
    std::string solutionStatus; // "proven optimal", "feasible heuristic", ...
    std::vector<FormulaEvidence> formulas;
    std::vector<ConstraintEvidence> constraints;
    std::optional<ObjectiveEvidence> objective;
};

} // namespace equilorien::explanations
