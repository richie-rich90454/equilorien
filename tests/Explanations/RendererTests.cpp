#include "Explanations/Renderer.h"
#include "TestHarness.h"

#include <string>

using namespace equilorien::explanations;

namespace {

ExplanationTrace sampleTrace()
{
    ExplanationTrace trace;
    trace.decisionId = "decision-1";
    trace.selectedAction = "Study math";
    trace.solutionStatus = "feasible heuristic";

    trace.evidence.push_back(EvidenceItem{"Expected grade", "0.82", "derived", "points"});

    ComparativeResult better;
    better.chosen = "Study math";
    better.alternative = "Study physics";
    better.result = "grade 0.82 vs 0.71";
    better.substantive = true;
    better.feasible = true;
    better.margin = 0.11;
    trace.comparisons.push_back(better);

    ComparativeResult tie;
    tie.chosen = "Study math";
    tie.alternative = "Study chemistry";
    tie.result = "both score 0.80";
    tie.substantive = false;
    tie.feasible = true;
    tie.margin = 0.0;
    trace.comparisons.push_back(tie);

    trace.sensitivity.push_back(SensitivityNote{"budget", "more than 8 hours", "plan becomes infeasible"});
    trace.limitations.push_back(Limitation{"Preparation time was estimated, not observed."});
    trace.formulas.push_back(FormulaEvidence{"score = sum(w_i * v_i)", "w=[0.4,0.6]", "preference model v3"});
    trace.constraints.push_back(ConstraintEvidence{"deadline", true, "due Friday"});
    trace.objective = ObjectiveEvidence{"expected grade", 0.82, "points"};
    return trace;
}

} // namespace

TEST(all_levels_derive_from_the_same_trace)
{
    const ExplanationTrace trace = sampleTrace();
    const std::string concise = renderExplanation(trace, ExplanationLevel::Concise);
    const std::string detailed = renderExplanation(trace, ExplanationLevel::Detailed);
    const std::string mathematical = renderExplanation(trace, ExplanationLevel::Mathematical);

    for (const std::string* text : {&concise, &detailed, &mathematical}) {
        EXPECT_TRUE(text->find("Study math") != std::string::npos);
        EXPECT_TRUE(text->find("Study physics") != std::string::npos);
    }

    EXPECT_TRUE(concise.find("Expected grade") == std::string::npos);
    EXPECT_TRUE(detailed.find("Expected grade") != std::string::npos);
    EXPECT_TRUE(detailed.find("Preparation time") != std::string::npos);
    EXPECT_TRUE(mathematical.find("score = sum(w_i * v_i)") != std::string::npos);
    EXPECT_TRUE(mathematical.find("deadline") != std::string::npos);
    EXPECT_TRUE(mathematical.find("expected grade") != std::string::npos);
    EXPECT_TRUE(mathematical.find("feasible heuristic") != std::string::npos);
}

TEST(ties_are_labeled_as_ties)
{
    const std::string text = renderExplanation(sampleTrace(), ExplanationLevel::Detailed);
    EXPECT_TRUE(text.find("tie-break") != std::string::npos);
    EXPECT_TRUE(text.find("not a substantive advantage") != std::string::npos);
}

TEST(missing_evidence_is_not_invented)
{
    const ExplanationTrace empty;
    const std::string text = renderExplanation(empty, ExplanationLevel::Mathematical);
    EXPECT_TRUE(text.find("Selected") == std::string::npos);
    EXPECT_TRUE(text.find("Sensitivity") == std::string::npos);
    EXPECT_TRUE(text.find("Limitations") == std::string::npos);
    EXPECT_TRUE(text.find("Formulas") == std::string::npos);
    EXPECT_TRUE(text.find("Constraints") == std::string::npos);
    EXPECT_TRUE(text.find("Objective") == std::string::npos);
    EXPECT_TRUE(text.find("Solver") == std::string::npos);
    EXPECT_TRUE(text.find("No explanation evidence") != std::string::npos);
}

TEST(sections_are_omitted_when_their_evidence_is_absent)
{
    ExplanationTrace trace;
    trace.decisionId = "decision-2";
    trace.selectedAction = "Rest";
    const std::string text = renderExplanation(trace, ExplanationLevel::Detailed);
    EXPECT_TRUE(text.find("Sensitivity") == std::string::npos);
    EXPECT_TRUE(text.find("Limitations") == std::string::npos);
    EXPECT_TRUE(text.find("Evidence") == std::string::npos);
}

TEST(a_partial_translator_overrides_only_its_own_sentences)
{
    const Translator translator = [](const std::string& templateId) {
        if (templateId == "explanation.selected") {
            return std::string("Ausgewählt: {action}");
        }
        return std::string{};
    };
    const std::string text =
        renderExplanation(sampleTrace(), ExplanationLevel::Concise, translator);
    EXPECT_TRUE(text.find("Ausgewählt: Study math") != std::string::npos);
    EXPECT_TRUE(text.find("Explanation for decision-1") != std::string::npos);
}
