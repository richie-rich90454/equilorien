#pragma once

#include "Decisions/Consequences.h"
#include "Explanations/Trace.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// The records below are computed evidence. buildExplanationTrace only
// translates them into a trace; it never adds claims that are not present.
struct BenefitEvidence {
    std::string action;
    std::optional<double> value;
    std::string unit;
    core::Availability availability{core::Availability::Known};
    std::string basis;
};

struct ConstraintEvidence {
    std::string name;
    bool satisfied{true};
    std::string detail;
};

struct DisplacedAlternative {
    std::string id;
    std::optional<double> value;
    std::string reason;
};

struct AssumptionRecord {
    std::string statement;
    std::string source;
    bool userProvided{false};
};

struct SensitivityRecord {
    std::string input;
    std::string threshold;
    std::string effect;
};

struct UncertaintyRecord {
    std::string description;
    std::optional<double> lower;
    std::optional<double> upper;
    std::string basis;
};

struct SolutionQuality {
    core::SolverStatus status{core::SolverStatus::FeasibleHeuristic};
    std::optional<double> objectiveValue;
    std::optional<double> bound;
    std::string note;
};

struct DecisionEvidence {
    std::string decisionId;
    std::string selectedAction;
    std::vector<BenefitEvidence> benefits;
    std::vector<ConstraintEvidence> constraints;
    std::vector<ConsequenceEvaluation> consequences;
    std::vector<DisplacedAlternative> displaced;
    std::vector<AssumptionRecord> assumptions;
    std::vector<SensitivityRecord> sensitivity;
    std::vector<UncertaintyRecord> uncertainty;
    SolutionQuality quality;
};

// Unknown values are rendered as "unknown", never as zero.
[[nodiscard]] explanations::ExplanationTrace buildExplanationTrace(const DecisionEvidence& evidence);

} // namespace equilorien::decisions
