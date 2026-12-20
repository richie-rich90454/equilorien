#include "Decisions/AdvancedMetrics.h"
#include "Decisions/DecisionEngine.h"
#include "Decisions/Metrics.h"
#include "Decisions/MinimumInput.h"
#include "TestHarness.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace equilorien;
using namespace equilorien::decisions;
using namespace equilorien::core;

Instant at(int minutes)
{
    return Instant(std::chrono::seconds(minutes * 60));
}

responsibilities::Responsibility makeResponsibility(
    const std::string& id,
    std::optional<int> remainingMinutes,
    std::optional<int> estimatedTypicalMinutes)
{
    responsibilities::Responsibility responsibility;
    responsibility.id = responsibilities::ResponsibilityId(id);
    responsibility.title = id;
    responsibility.status = responsibilities::LifecycleState::Active;
    if (remainingMinutes) {
        responsibility.remainingEffort =
            Metric<Duration>::known(Duration::fromMinutes(*remainingMinutes));
    } else {
        responsibility.remainingEffort = Metric<Duration>::unknown();
    }
    if (estimatedTypicalMinutes) {
        responsibilities::EffortEstimate estimate{
            Duration::fromMinutes(*estimatedTypicalMinutes * 0.8),
            Duration::fromMinutes(*estimatedTypicalMinutes),
            Duration::fromMinutes(*estimatedTypicalMinutes * 1.2)};
        responsibility.estimatedEffort = Metric<responsibilities::EffortEstimate>::known(estimate);
    }
    return responsibility;
}

ActionOption makeAction(
    const std::string& id,
    ActionKind kind,
    int effortNowMinutes,
    int deferredMinutes = 0)
{
    ActionOption action;
    action.id = id;
    action.kind = kind;
    action.effortNow = Duration::fromMinutes(effortNowMinutes);
    action.deferredEffort = Duration::fromMinutes(deferredMinutes);
    return action;
}

DecisionContext baseContext()
{
    DecisionContext context;
    context.evaluation.id = "context";
    context.evaluation.objectiveId = "assessment-score-improvement";
    context.evaluation.horizon = Interval::unbounded();
    context.evaluation.availableEffort = Duration::fromMinutes(120);
    context.now = at(0);
    return context;
}

const DecisionAlternative* findAlternativeByAction(const DecisionResult& result, const std::string& actionId)
{
    for (const DecisionAlternative& alternative : result.alternatives) {
        for (const ActionOutcome& outcome : alternative.outcomes) {
            if (outcome.actionId == actionId) {
                return &alternative;
            }
        }
    }
    return nullptr;
}

const ValueOfInformationEntry* findVoiEntry(const ValueOfInformationReport& report, const std::string& inputId)
{
    for (const ValueOfInformationEntry& entry : report.ranked) {
        if (entry.inputId == inputId) {
            return &entry;
        }
    }
    return nullptr;
}

const AdvancedMetricValue* findAdvanced(const std::vector<AdvancedMetricValue>& values, MetricKind kind)
{
    const auto found = std::find_if(values.begin(), values.end(), [&](const AdvancedMetricValue& value) {
        return value.kind == kind;
    });
    return found == values.end() ? nullptr : &*found;
}

} // namespace

TEST(engine_evaluates_actions_rather_than_responsibilities)
{
    const PreparationBenefitModel benefit;
    const ThreePointDurationModel duration;
    const DecisionEngine engine(benefit, duration);

    ResponsibilityDecision decision;
    decision.responsibility = makeResponsibility("essay", 60, std::nullopt);
    decision.actions = {
        makeAction("complete", ActionKind::CompleteNow, 60),
        makeAction("minimum", ActionKind::MinimumRequiredPortion, 20),
        makeAction("nothing", ActionKind::DoNothing, 0, 60),
    };

    const DecisionResult result = engine.evaluate(baseContext(), {decision});
    EXPECT_TRUE(result.status == SolverStatus::ProvenOptimal);
    EXPECT_EQ(result.alternatives.size(), std::size_t{3});

    const DecisionAlternative* complete = findAlternativeByAction(result, "complete");
    const DecisionAlternative* minimum = findAlternativeByAction(result, "minimum");
    const DecisionAlternative* nothing = findAlternativeByAction(result, "nothing");
    EXPECT_TRUE(complete != nullptr);
    EXPECT_TRUE(minimum != nullptr);
    EXPECT_TRUE(nothing != nullptr);
    if (complete == nullptr || minimum == nullptr || nothing == nullptr) {
        return;
    }

    EXPECT_TRUE(complete->objectiveValue.has_value());
    EXPECT_TRUE(minimum->objectiveValue.has_value());
    EXPECT_TRUE(nothing->objectiveValue.has_value());
    if (complete->objectiveValue && minimum->objectiveValue && nothing->objectiveValue) {
        EXPECT_NEAR(*complete->objectiveValue, 12.0, 1e-9);
        EXPECT_NEAR(*minimum->objectiveValue, 4.0, 1e-9);
        EXPECT_NEAR(*nothing->objectiveValue, 0.0, 1e-9);
    }
    EXPECT_EQ(complete->totalEffortNow, Duration::fromMinutes(60));
    EXPECT_EQ(nothing->totalDeferredEffort, Duration::fromMinutes(60));
    EXPECT_EQ(result.alternatives.front().outcomes.front().actionId, std::string("complete"));
}

TEST(engine_uses_windows_commitments_and_resources)
{
    const PreparationBenefitModel benefit;
    const ThreePointDurationModel duration;
    const DecisionEngine engine(benefit, duration);

    DecisionContext context = baseContext();
    context.evaluation.availableEffort = std::nullopt;
    context.evaluation.horizon = Interval(at(0), at(120));
    context.availableWindows = {Interval(at(0), at(60))};
    context.commitments = {Interval(at(15), at(30))};
    context.protectedTime = {Interval(at(45), at(60))};
    context.resourceIds = {"room-1"};

    ResponsibilityDecision decision;
    decision.responsibility = makeResponsibility("lab", 120, std::nullopt);
    decision.actions = {
        makeAction("thirty", ActionKind::CompleteNow, 30),
        makeAction("forty-five", ActionKind::CompleteNow, 45),
    };
    decision.actions.front().requiredResourceIds = {"room-2"};

    const DecisionResult result = engine.evaluate(context, {decision});
    const DecisionAlternative* thirty = findAlternativeByAction(result, "thirty");
    const DecisionAlternative* fortyFive = findAlternativeByAction(result, "forty-five");
    EXPECT_TRUE(thirty != nullptr);
    EXPECT_TRUE(fortyFive != nullptr);
    if (thirty != nullptr) {
        // 60 minutes of window minus 15 committed minus 15 protected = 30.
        EXPECT_TRUE(thirty->feasible);
        EXPECT_FALSE(thirty->respectsProtectedRequirements);
    }
    if (fortyFive != nullptr) {
        EXPECT_FALSE(fortyFive->feasible);
    }
}

TEST(unknown_input_stays_unknown_without_a_built_in_assumption)
{
    const PreparationBenefitModel benefit;
    const ThreePointDurationModel duration;
    const DecisionEngine engine(benefit, duration);

    ResponsibilityDecision decision;
    decision.responsibility = makeResponsibility("mystery", std::nullopt, std::nullopt);
    decision.actions = {makeAction("work", ActionKind::CompleteNow, 30)};

    DecisionContext context = baseContext();
    context.allowBuiltInAssumptions = false;
    const DecisionResult unknown = engine.evaluate(context, {decision});
    EXPECT_EQ(unknown.alternatives.size(), std::size_t{1});
    const ActionOutcome& unknownOutcome = unknown.alternatives.front().outcomes.front();
    EXPECT_EQ(unknownOutcome.remainingEffort.availability, Availability::Unknown);
    EXPECT_FALSE(unknownOutcome.remainingEffort.value.has_value());
    EXPECT_EQ(unknownOutcome.benefit.availability, Availability::Unknown);
    EXPECT_FALSE(unknown.alternatives.front().objectiveValue.has_value());

    context.allowBuiltInAssumptions = true;
    const DecisionResult fallback = engine.evaluate(context, {decision});
    const ActionOutcome& fallbackOutcome = fallback.alternatives.front().outcomes.front();
    EXPECT_EQ(fallbackOutcome.remainingEffort.level, InputLevel::BuiltInAssumption);
    EXPECT_EQ(fallbackOutcome.remainingEffort.availability, Availability::Defaulted);
    EXPECT_TRUE(fallbackOutcome.remainingEffort.value.has_value());
    if (fallbackOutcome.remainingEffort.value) {
        EXPECT_NEAR(*fallbackOutcome.remainingEffort.value, 30.0, 1e-12);
    }
}

TEST(minimum_input_resolver_follows_the_six_levels)
{
    std::vector<InputCandidate> candidates{
        InputCandidate{InputLevel::BuiltInAssumption, 30.0, Availability::Defaulted, "built-in", "minutes", std::nullopt},
        InputCandidate{InputLevel::CredibleHistory, 90.0, Availability::Estimated, "history", "minutes", std::nullopt},
        InputCandidate{InputLevel::AuthoritativeUserValue, 45.0, Availability::Known, "user", "minutes", std::nullopt},
        InputCandidate{InputLevel::ExistingConfiguration, 60.0, Availability::Known, "config", "minutes", std::nullopt},
        InputCandidate{InputLevel::ApprovedPreset, 120.0, Availability::Defaulted, "preset", "minutes", std::nullopt},
    };

    const auto expectLevel = [&](InputLevel level, double value) {
        const ResolvedInput resolved = resolveMinimumInput("effort", candidates);
        EXPECT_EQ(resolved.level, level);
        EXPECT_TRUE(resolved.value.has_value());
        if (resolved.value) {
            EXPECT_NEAR(*resolved.value, value, 1e-12);
        }
    };

    expectLevel(InputLevel::AuthoritativeUserValue, 45.0);
    candidates.erase(candidates.begin() + 2); // user
    expectLevel(InputLevel::ExistingConfiguration, 60.0);
    candidates.erase(candidates.begin() + 2); // configuration
    expectLevel(InputLevel::CredibleHistory, 90.0);
    candidates.erase(candidates.begin() + 1); // history
    expectLevel(InputLevel::ApprovedPreset, 120.0);
    candidates.erase(candidates.begin() + 1); // preset
    expectLevel(InputLevel::BuiltInAssumption, 30.0);
    candidates.clear();

    const ResolvedInput missing = resolveMinimumInput("effort", candidates);
    EXPECT_EQ(missing.level, InputLevel::Unknown);
    EXPECT_EQ(missing.availability, Availability::Unknown);
    EXPECT_FALSE(missing.value.has_value());

    // A source that exists but establishes nothing does not become zero.
    const ResolvedInput skipped = resolveMinimumInput(
        "effort",
        {
            InputCandidate{InputLevel::AuthoritativeUserValue, 45.0, Availability::Unknown, "user", "minutes", std::nullopt},
            InputCandidate{InputLevel::ExistingConfiguration, 60.0, Availability::Known, "config", "minutes", std::nullopt},
        });
    EXPECT_EQ(skipped.level, InputLevel::ExistingConfiguration);
    EXPECT_TRUE(skipped.value.has_value());
    if (skipped.value) {
        EXPECT_NEAR(*skipped.value, 60.0, 1e-12);
    }
}

TEST(value_of_information_prompts_change_with_decision_impact)
{
    const PreparationBenefitModel benefit;
    const ThreePointDurationModel duration;
    const DecisionEngine engine(benefit, duration);

    ResponsibilityDecision decision;
    decision.responsibility = makeResponsibility("quiz", 60, std::nullopt);
    decision.actions = {
        makeAction("complete", ActionKind::CompleteNow, 60),
        makeAction("minimum", ActionKind::MinimumRequiredPortion, 15),
        makeAction("nothing", ActionKind::DoNothing, 0, 60),
    };

    DecisionContext context = baseContext();
    context.evaluation.availableEffort = Duration::fromMinutes(50);
    UncertainDecisionInput input;
    input.id = "capacity";
    input.label = "available preparation time";
    input.role = UncertainDecisionInput::Role::AvailableEffort;
    input.plausibleValues = {20.0, 50.0};
    context.uncertainInputs = {input};

    const DecisionResult noImpact = engine.evaluate(context, {decision});
    const ValueOfInformationEntry* noImpactEntry =
        findVoiEntry(noImpact.valueOfInformation, "capacity");
    EXPECT_TRUE(noImpactEntry != nullptr);
    if (noImpactEntry != nullptr) {
        EXPECT_FALSE(noImpactEntry->changesRecommendation);
        EXPECT_TRUE(noImpactEntry->prompt.empty());
    }

    context.uncertainInputs.front().plausibleValues = {70.0, 90.0};
    const DecisionResult withImpact = engine.evaluate(context, {decision});
    const ValueOfInformationEntry* impactEntry =
        findVoiEntry(withImpact.valueOfInformation, "capacity");
    EXPECT_TRUE(impactEntry != nullptr);
    if (impactEntry != nullptr) {
        EXPECT_TRUE(impactEntry->changesRecommendation);
        EXPECT_FALSE(impactEntry->prompt.empty());
        EXPECT_TRUE(impactEntry->decisionImpact > 0.0);
    }
    EXPECT_TRUE((noImpactEntry != nullptr ? noImpactEntry->prompt : std::string{})
        != (impactEntry != nullptr ? impactEntry->prompt : std::string{}));
}

TEST(advanced_metrics_are_computed_from_declared_inputs)
{
    AdvancedMetricInputs inputs;
    core::Provenance minutes;
    minutes.unit = "minutes";
    inputs.switchTime = Metric<Duration>::known(Duration::fromMinutes(10), minutes);
    inputs.interruptionCount = Metric<int>::known(3);
    inputs.externalProcessingTime = Metric<Duration>::known(Duration::fromMinutes(120), minutes);
    inputs.estimateIntervalWidth = Metric<double>::known(4.0);
    inputs.riskExposures = {
        Metric<double>::known(1.0),
        Metric<double>::known(1.0),
        Metric<double>::known(2.0),
    };

    const std::vector<AdvancedMetricValue> values = computeAdvancedMetrics(inputs);
    EXPECT_EQ(values.size(), std::size_t{11});

    const AdvancedMetricValue* interruption = findAdvanced(values, MetricKind::InterruptionCost);
    EXPECT_TRUE(interruption != nullptr);
    if (interruption != nullptr && interruption->value) {
        EXPECT_NEAR(*interruption->value, 30.0, 1e-12);
        EXPECT_EQ(interruption->unit, std::string("minutes"));
    }

    const AdvancedMetricValue* external = findAdvanced(values, MetricKind::ExternalProcessingTime);
    EXPECT_TRUE(external != nullptr);
    if (external != nullptr && external->value) {
        EXPECT_NEAR(*external->value, 120.0, 1e-12);
    }

    const AdvancedMetricValue* confidence = findAdvanced(values, MetricKind::ConfidenceInEstimates);
    EXPECT_TRUE(confidence != nullptr);
    if (confidence != nullptr && confidence->value) {
        EXPECT_NEAR(*confidence->value, 0.2, 1e-12);
        EXPECT_EQ(confidence->availability, Availability::Derived);
    }

    const AdvancedMetricValue* risk = findAdvanced(values, MetricKind::RiskConcentration);
    EXPECT_TRUE(risk != nullptr);
    if (risk != nullptr && risk->value) {
        EXPECT_NEAR(*risk->value, 0.375, 1e-12);
    }

    // A metric without its declared input stays unknown, never zero.
    const AdvancedMetricValue* recovery = findAdvanced(values, MetricKind::RecoveryEffort);
    EXPECT_TRUE(recovery != nullptr);
    if (recovery != nullptr) {
        EXPECT_EQ(recovery->availability, Availability::Unknown);
        EXPECT_FALSE(recovery->value.has_value());
    }

    inputs.riskExposures[1] = Metric<double>::unknown();
    const std::vector<AdvancedMetricValue> partial = computeAdvancedMetrics(inputs);
    const AdvancedMetricValue* partialRisk = findAdvanced(partial, MetricKind::RiskConcentration);
    EXPECT_TRUE(partialRisk != nullptr);
    if (partialRisk != nullptr) {
        EXPECT_EQ(partialRisk->availability, Availability::Unknown);
        EXPECT_FALSE(partialRisk->value.has_value());
    }
}

TEST(provenance_keeps_unit_context_and_uncertainty)
{
    core::Provenance provenance;
    provenance.source = MetricSource::Observation;
    provenance.author = "teacher";
    provenance.observedAt = at(120);
    provenance.modelVersion = "model-3";
    provenance.unit = "minutes";
    provenance.context = "assessment-preparation";
    provenance.uncertainty = MetricUncertainty{40.0, 50.0, "estimate range"};

    const Metric<Duration> known = Metric<Duration>::known(Duration::fromMinutes(45), provenance);
    EXPECT_EQ(known.availability(), Availability::Known);
    EXPECT_TRUE(known.hasValue());
    EXPECT_NEAR(known.value().minutes(), 45.0, 1e-12);
    EXPECT_EQ(known.provenance().unit, std::string("minutes"));
    EXPECT_EQ(known.provenance().context, std::string("assessment-preparation"));
    EXPECT_TRUE(known.provenance().uncertainty.has_value());
    if (known.provenance().uncertainty) {
        EXPECT_NEAR(known.provenance().uncertainty->lower, 40.0, 1e-12);
        EXPECT_NEAR(known.provenance().uncertainty->upper, 50.0, 1e-12);
    }

    const Metric<Duration> unknown = Metric<Duration>::unknown(provenance);
    EXPECT_EQ(unknown.availability(), Availability::Unknown);
    EXPECT_FALSE(unknown.hasValue());
    EXPECT_EQ(unknown.provenance().unit, std::string("minutes"));

    const Metric<Duration> notApplicable = Metric<Duration>::notApplicable();
    EXPECT_EQ(notApplicable.availability(), Availability::NotApplicable);
    EXPECT_FALSE(notApplicable.hasValue());
}
