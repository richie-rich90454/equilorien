#include "Decisions/Explanation.h"

#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace equilorien::decisions {
namespace {

std::string numberText(double value)
{
    std::ostringstream stream;
    stream << std::setprecision(6) << std::defaultfloat << value;
    return stream.str();
}

std::string availabilityText(core::Availability availability)
{
    switch (availability) {
    case core::Availability::Known: return "known";
    case core::Availability::Estimated: return "estimated";
    case core::Availability::Defaulted: return "defaulted";
    case core::Availability::Derived: return "derived";
    case core::Availability::Unknown: return "unknown";
    case core::Availability::NotApplicable: return "not applicable";
    }
    return "unknown";
}

} // namespace

explanations::ExplanationTrace buildExplanationTrace(const DecisionEvidence& evidence)
{
    explanations::ExplanationTrace trace;
    trace.decisionId = evidence.decisionId;
    trace.selectedAction = evidence.selectedAction;
    trace.solutionStatus = core::toString(evidence.quality.status);

    if (evidence.selectedAction.empty()) {
        trace.limitations.push_back(explanations::Limitation{"no action was selected"});
    }

    for (const BenefitEvidence& benefit : evidence.benefits) {
        std::string value = benefit.value ? numberText(*benefit.value) : "unknown";
        if (benefit.availability == core::Availability::NotApplicable) {
            value = "not applicable";
        }
        std::string source = availabilityText(benefit.availability);
        if (!benefit.basis.empty()) {
            source += " (" + benefit.basis + ")";
        }
        trace.evidence.push_back(explanations::EvidenceItem{
            "benefit: " + benefit.action, value, source, benefit.unit});
        if (!benefit.value && benefit.availability != core::Availability::NotApplicable) {
            trace.limitations.push_back(
                explanations::Limitation{"benefit for '" + benefit.action + "' is unknown, not zero"});
        }
    }

    for (const ConstraintEvidence& constraint : evidence.constraints) {
        std::string detail = constraint.satisfied ? "satisfied" : "violated";
        if (!constraint.detail.empty()) {
            detail += " (" + constraint.detail + ")";
        }
        trace.evidence.push_back(explanations::EvidenceItem{
            "constraint: " + constraint.name, detail, "constraint check", ""});
    }

    for (const ConsequenceEvaluation& consequence : evidence.consequences) {
        const bool known = consequence.availability == core::Availability::Known;
        trace.evidence.push_back(explanations::EvidenceItem{
            std::string("consequence: ") + toString(consequence.kind),
            known ? numberText(consequence.magnitude) : "unknown",
            availabilityText(consequence.availability),
            consequence.unit});
        if (consequence.eligibilityLost) {
            trace.limitations.push_back(explanations::Limitation{"deadline consequence removes eligibility"});
        }
        if (!known) {
            trace.limitations.push_back(explanations::Limitation{
                "consequence '" + std::string(toString(consequence.kind)) + "' is unknown, not zero"});
        }
    }

    for (const DisplacedAlternative& displaced : evidence.displaced) {
        explanations::ComparativeResult comparison;
        comparison.chosen = trace.selectedAction;
        comparison.alternative = displaced.id;
        comparison.result = displaced.value ? "value " + numberText(*displaced.value) : "value unknown";
        if (!displaced.reason.empty()) {
            comparison.result += " (" + displaced.reason + ")";
        }
        comparison.substantive = displaced.value.has_value();
        trace.comparisons.push_back(std::move(comparison));
    }

    for (const AssumptionRecord& assumption : evidence.assumptions) {
        std::string text = "assumption: " + assumption.statement;
        if (!assumption.source.empty()) {
            text += " [source: " + assumption.source + "]";
        }
        if (assumption.userProvided) {
            text += " [user-provided]";
        }
        trace.limitations.push_back(explanations::Limitation{std::move(text)});
    }

    for (const SensitivityRecord& sensitivity : evidence.sensitivity) {
        trace.sensitivity.push_back(explanations::SensitivityNote{
            sensitivity.input, sensitivity.threshold, sensitivity.effect});
    }

    for (const UncertaintyRecord& uncertainty : evidence.uncertainty) {
        std::string text = "uncertainty: " + uncertainty.description;
        if (uncertainty.lower && uncertainty.upper) {
            text += " [" + numberText(*uncertainty.lower) + ", " + numberText(*uncertainty.upper) + "]";
        }
        if (!uncertainty.basis.empty()) {
            text += " (" + uncertainty.basis + ")";
        }
        trace.limitations.push_back(explanations::Limitation{std::move(text)});
    }

    trace.evidence.push_back(explanations::EvidenceItem{
        "solution status", core::toString(evidence.quality.status), "solver", ""});
    if (evidence.quality.objectiveValue) {
        trace.evidence.push_back(explanations::EvidenceItem{
            "objective value", numberText(*evidence.quality.objectiveValue), "solver", ""});
    }
    if (evidence.quality.bound) {
        trace.evidence.push_back(explanations::EvidenceItem{
            "objective bound", numberText(*evidence.quality.bound), "solver", ""});
    }
    if (!evidence.quality.note.empty()) {
        trace.evidence.push_back(explanations::EvidenceItem{
            "solution note", evidence.quality.note, "solver", ""});
    }

    switch (evidence.quality.status) {
    case core::SolverStatus::NoFeasibleWithinLimit:
        trace.limitations.push_back(explanations::Limitation{
            "no feasible plan was found within the search limit; this is not proof that none exists"});
        break;
    case core::SolverStatus::FeasibleHeuristic:
        if (!evidence.quality.bound) {
            trace.limitations.push_back(explanations::Limitation{
                "no optimality bound was established for the heuristic solution"});
        }
        break;
    case core::SolverStatus::Infeasible:
        trace.limitations.push_back(explanations::Limitation{"the declared model is infeasible"});
        break;
    case core::SolverStatus::Stale:
        trace.limitations.push_back(explanations::Limitation{
            "the result is stale relative to the current state"});
        break;
    case core::SolverStatus::Cancelled:
        trace.limitations.push_back(explanations::Limitation{
            "the search was cancelled; the result is partial"});
        break;
    case core::SolverStatus::ProvenOptimal:
    case core::SolverStatus::FeasibleWithBound:
    case core::SolverStatus::InvalidInput:
        break;
    }

    return trace;
}

} // namespace equilorien::decisions
