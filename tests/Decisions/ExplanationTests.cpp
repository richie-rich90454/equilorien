#include "Decisions/Consequences.h"
#include "Decisions/Explanation.h"
#include "TestHarness.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>

namespace {

using namespace equilorien;
using namespace equilorien::decisions;
using namespace equilorien::core;

Instant at(int minutes)
{
    return Instant(std::chrono::seconds(minutes * 60));
}

bool mentions(const std::vector<explanations::Limitation>& limitations, const std::string& text)
{
    return std::any_of(limitations.begin(), limitations.end(), [&text](const explanations::Limitation& limitation) {
        return limitation.description.find(text) != std::string::npos;
    });
}

} // namespace

TEST(explanation_trace_is_built_from_evidence_only)
{
    DeadlineConsequenceModel deadline;
    deadline.kind = ConsequenceKind::BinaryEligibilityLoss;
    deadline.deadline = at(60);

    DecisionEvidence evidence;
    evidence.decisionId = "decision-1";
    evidence.selectedAction = "submit essay";
    evidence.benefits = {
        BenefitEvidence{"submit essay", 12.5, "points", Availability::Known, "benefit model"},
        BenefitEvidence{"revise essay", std::nullopt, "points", Availability::Unknown, "no estimate"},
    };
    evidence.constraints = {ConstraintEvidence{"deadline", true, "before Friday"}};
    evidence.consequences = {evaluateDeadlineConsequence(deadline, at(90))};
    evidence.displaced = {DisplacedAlternative{"watch tv", 3.0, "lower value"}};
    evidence.assumptions = {AssumptionRecord{"effort is 30 min", "user", true}};
    evidence.sensitivity = {SensitivityRecord{"grade weight", "> 0.3", "recommendation changes"}};
    evidence.uncertainty = {UncertaintyRecord{"grade estimate", 70.0, 90.0, "observed interval"}};
    evidence.quality = SolutionQuality{SolverStatus::FeasibleHeuristic, 12.5, std::nullopt, "heuristic search"};

    const explanations::ExplanationTrace trace = buildExplanationTrace(evidence);

    EXPECT_EQ(trace.decisionId, std::string("decision-1"));
    EXPECT_EQ(trace.selectedAction, std::string("submit essay"));
    EXPECT_EQ(trace.solutionStatus, std::string("feasible heuristic"));
    EXPECT_EQ(trace.comparisons.size(), std::size_t{1});
    EXPECT_EQ(trace.sensitivity.size(), std::size_t{1});

    bool sawUnknownBenefit = false;
    bool sawZeroForUnknown = false;
    for (const explanations::EvidenceItem& item : trace.evidence) {
        if (item.label == "benefit: revise essay") {
            sawUnknownBenefit = item.value == "unknown";
            sawZeroForUnknown = item.value == "0";
        }
    }
    EXPECT_TRUE(sawUnknownBenefit);
    EXPECT_FALSE(sawZeroForUnknown);

    EXPECT_TRUE(mentions(trace.limitations, "assumption:"));
    EXPECT_TRUE(mentions(trace.limitations, "uncertainty:"));
    EXPECT_TRUE(mentions(trace.limitations, "no optimality bound"));
    EXPECT_TRUE(mentions(trace.limitations, "eligibility"));
    EXPECT_TRUE(mentions(trace.limitations, "is unknown, not zero"));
}

TEST(explanation_trace_reports_solver_caveats)
{
    DecisionEvidence evidence;
    evidence.decisionId = "decision-2";
    evidence.selectedAction = "plan B";
    evidence.quality = SolutionQuality{SolverStatus::NoFeasibleWithinLimit, std::nullopt, std::nullopt, ""};

    const explanations::ExplanationTrace trace = buildExplanationTrace(evidence);
    EXPECT_EQ(trace.solutionStatus, std::string("no feasible plan within limit"));
    EXPECT_TRUE(mentions(trace.limitations, "not proof that none exists"));

    DecisionEvidence stale;
    stale.decisionId = "decision-3";
    stale.quality = SolutionQuality{SolverStatus::Stale, std::nullopt, std::nullopt, ""};
    const explanations::ExplanationTrace staleTrace = buildExplanationTrace(stale);
    EXPECT_TRUE(mentions(staleTrace.limitations, "stale"));
}
