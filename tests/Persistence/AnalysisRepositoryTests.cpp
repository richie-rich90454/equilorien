#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Transaction.h"

#include "Core/Uuid.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <chrono>

using namespace equilorien;
using namespace equilorien::persistence;

TEST(metricAndModelDefinitionsAreKeyedAndTyped)
{
    testing::PersistenceFixture fixture;
    MetricDefinitionRepository metrics(fixture.connection());
    ModelCatalogRepository models(fixture.connection());

    MetricDefinitionRecord urgency;
    urgency.metricKey = "urgency";
    urgency.name = "Urgency";
    urgency.unit = "score";
    auto storedUrgency = metrics.insert(urgency);
    EXPECT_TRUE(storedUrgency.hasValue());
    EXPECT_FALSE(metrics.insert(urgency).hasValue()); // metric_key UNIQUE

    auto found = metrics.findByKey("urgency");
    EXPECT_TRUE(found.hasValue());
    EXPECT_TRUE(found.value().has_value());
    EXPECT_EQ(found.value()->id, storedUrgency.value().id);

    storedUrgency.value().direction = "lower_is_better";
    EXPECT_TRUE(metrics.update(storedUrgency.value()).ok());
    EXPECT_FALSE(metrics.update(MetricDefinitionRecord{}).ok());
    auto listedMetrics = metrics.list();
    EXPECT_TRUE(listedMetrics.hasValue());
    EXPECT_EQ(listedMetrics.value().size(), std::size_t{1});
    EXPECT_TRUE(metrics.remove(storedUrgency.value().id).ok());

    ModelDefinitionRecord duration;
    duration.modelKey = "linear";
    duration.name = "Linear duration";
    duration.formula = "minutes = pages * 2";
    auto storedDuration = models.insert(ModelKind::Duration, duration);
    EXPECT_TRUE(storedDuration.hasValue());
    EXPECT_FALSE(models.insert(ModelKind::Duration, duration).hasValue()); // key UNIQUE per table

    // The same key is independent across the three tables.
    ModelDefinitionRecord consequence = duration;
    consequence.name = "Consequence";
    EXPECT_TRUE(models.insert(ModelKind::Consequence, consequence).hasValue());
    auto durationByKey = models.findByKey(ModelKind::Duration, "linear");
    EXPECT_TRUE(durationByKey.hasValue());
    EXPECT_TRUE(durationByKey.value().has_value());
    auto consequenceByKey = models.findByKey(ModelKind::Consequence, "linear");
    EXPECT_TRUE(consequenceByKey.hasValue());
    EXPECT_TRUE(consequenceByKey.value().has_value());

    // An id from one table does not resolve through another.
    auto wrongKind = models.get(ModelKind::Recovery, storedDuration.value().id);
    EXPECT_TRUE(wrongKind.hasValue());
    EXPECT_FALSE(wrongKind.value().has_value());

    ModelDefinitionRecord renamed = storedDuration.value();
    renamed.name = "Renamed";
    EXPECT_TRUE(models.update(ModelKind::Duration, renamed).ok());
    EXPECT_FALSE(models.update(ModelKind::Duration, ModelDefinitionRecord{}).ok());
    auto durations = models.list(ModelKind::Duration);
    EXPECT_TRUE(durations.hasValue());
    EXPECT_EQ(durations.value().size(), std::size_t{1});
    EXPECT_EQ(durations.value()[0].name, std::string("Renamed"));

    EXPECT_TRUE(models.remove(ModelKind::Duration, storedDuration.value().id).ok());
    EXPECT_FALSE(models.remove(ModelKind::Duration, storedDuration.value().id).ok());
}

TEST(decisionPreferencesAndCalibrationModelsRoundTrip)
{
    testing::PersistenceFixture fixture;
    DecisionPreferenceRepository preferences(fixture.connection());
    CalibrationModelRepository calibration(fixture.connection());

    DecisionPreferenceRecord preference;
    preference.name = "academic_first";
    preference.weight = 2.0;
    auto stored = preferences.insert(preference);
    EXPECT_TRUE(stored.hasValue());
    EXPECT_FALSE(preferences.insert(preference).hasValue()); // name UNIQUE
    auto byName = preferences.findByName("academic_first");
    EXPECT_TRUE(byName.hasValue());
    EXPECT_TRUE(byName.value().has_value());

    stored.value().weight = 3.0;
    EXPECT_TRUE(preferences.update(stored.value()).ok());
    auto listed = preferences.list();
    EXPECT_TRUE(listed.hasValue());
    EXPECT_EQ(listed.value()[0].weight, 3.0);
    EXPECT_TRUE(preferences.remove(stored.value().id).ok());

    CalibrationModelRecord model;
    model.modelKey = "duration-v1";
    model.name = "Duration";
    model.parameters = R"({"slope":0.5})";
    auto storedModel = calibration.insert(model);
    EXPECT_TRUE(storedModel.hasValue());
    EXPECT_FALSE(calibration.insert(model).hasValue()); // model_key UNIQUE
    auto byKey = calibration.findByKey("duration-v1");
    EXPECT_TRUE(byKey.hasValue());
    EXPECT_TRUE(byKey.value().has_value());
    EXPECT_TRUE(calibration.remove(storedModel.value().id).ok());
}

TEST(allocationRunOwnsEntriesAndAlternatives)
{
    testing::PersistenceFixture fixture;
    ResourceBudgetRepository budgets(fixture.connection());
    AllocationRunRepository runs(fixture.connection());

    ResourceBudgetRecord budget;
    budget.name = "Weekly time";
    budget.totalAmount = 600.0;
    auto storedBudget = budgets.insert(budget);
    EXPECT_TRUE(storedBudget.hasValue());
    EXPECT_FALSE(storedBudget.value().periodStart.has_value());

    AllocationRunRecord run;
    run.name = "Week 12";
    auto storedRun = runs.insert(run);
    EXPECT_TRUE(storedRun.hasValue());

    AllocationEntryRecord entry;
    entry.runId = storedRun.value().id;
    entry.budgetId = storedBudget.value().id;
    entry.allocatedAmount = 120.0;
    EXPECT_TRUE(runs.addEntry(entry).hasValue());
    AllocationEntryRecord negative = entry;
    negative.allocatedAmount = -1.0;
    EXPECT_FALSE(runs.addEntry(negative).hasValue());

    AllocationAlternativeRecord alternative;
    alternative.runId = storedRun.value().id;
    alternative.label = "Aggressive";
    alternative.score = 0.5;
    EXPECT_TRUE(runs.addAlternative(alternative).hasValue());
    AllocationAlternativeRecord duplicate = alternative;
    EXPECT_FALSE(runs.addAlternative(duplicate).hasValue()); // UNIQUE(run_id, label)

    auto entries = runs.listEntries(storedRun.value().id);
    EXPECT_TRUE(entries.hasValue());
    EXPECT_EQ(entries.value().size(), std::size_t{1});
    auto alternatives = runs.listAlternatives(storedRun.value().id);
    EXPECT_TRUE(alternatives.hasValue());
    EXPECT_EQ(alternatives.value().size(), std::size_t{1});

    // Deleting the run cascades to entries and alternatives; the budget stays.
    EXPECT_TRUE(runs.remove(storedRun.value().id).ok());
    auto entriesAfter = runs.listEntries(storedRun.value().id);
    EXPECT_TRUE(entriesAfter.hasValue());
    EXPECT_EQ(entriesAfter.value().size(), std::size_t{0});
    auto budgetAfter = budgets.get(storedBudget.value().id);
    EXPECT_TRUE(budgetAfter.hasValue());
    EXPECT_TRUE(budgetAfter.value().has_value());
}

TEST(scenarioResultsAndPlanReferencesBelongToOneScenario)
{
    testing::PersistenceFixture fixture;
    ScenarioRepository scenarios(fixture.connection());
    PlanRepository plans(fixture.connection());

    ScenarioRecord scenario;
    scenario.name = "What if I drop a course?";
    auto storedScenario = scenarios.insert(scenario);
    EXPECT_TRUE(storedScenario.hasValue());

    PlanRecord plan;
    plan.name = "Result plan";
    auto storedPlan = plans.insert(plan);
    EXPECT_TRUE(storedPlan.hasValue());

    ScenarioResultRecord result;
    result.scenarioId = storedScenario.value().id;
    result.metricKey = "projected_gpa";
    result.metricValue = 0.0;
    EXPECT_TRUE(scenarios.addResult(result).hasValue());
    ScenarioResultRecord unknown = result;
    unknown.metricKey = "slack";
    unknown.metricValue.reset();
    EXPECT_TRUE(scenarios.addResult(unknown).hasValue());

    auto results = scenarios.listResults(storedScenario.value().id);
    EXPECT_TRUE(results.hasValue());
    EXPECT_EQ(results.value().size(), std::size_t{2});
    EXPECT_EQ(results.value()[0].metricKey, std::string("projected_gpa")); // stable by key
    EXPECT_TRUE(results.value()[0].metricValue.has_value());             // zero, not NULL
    EXPECT_FALSE(results.value()[1].metricValue.has_value());            // NULL kept

    ScenarioPlanReferenceRecord reference;
    reference.scenarioId = storedScenario.value().id;
    reference.planId = storedPlan.value().id;
    EXPECT_TRUE(scenarios.addPlanReference(reference).hasValue());
    EXPECT_FALSE(scenarios.addPlanReference(reference).hasValue()); // (scenario, plan, role) UNIQUE

    auto references = scenarios.listPlanReferences(storedScenario.value().id);
    EXPECT_TRUE(references.hasValue());
    EXPECT_EQ(references.value().size(), std::size_t{1});

    // Discarding the scenario cascades to its results and references.
    EXPECT_TRUE(scenarios.discard(storedScenario.value().id).ok());
    auto resultsAfter = scenarios.listResults(storedScenario.value().id);
    EXPECT_TRUE(resultsAfter.hasValue());
    EXPECT_EQ(resultsAfter.value().size(), std::size_t{0});
    auto referencesAfter = scenarios.listPlanReferences(storedScenario.value().id);
    EXPECT_TRUE(referencesAfter.hasValue());
    EXPECT_EQ(referencesAfter.value().size(), std::size_t{0});
}

TEST(decisionAssumptionsAndExplanationsAttachToTheirParents)
{
    testing::PersistenceFixture fixture;
    DecisionRunRepository runs(fixture.connection());
    DecisionResultRepository results(fixture.connection());

    DecisionRunRecord run;
    run.question = "Which task next?";
    auto storedRun = runs.insert(run);
    EXPECT_TRUE(storedRun.hasValue());

    DecisionAssumptionRecord assumption;
    assumption.runId = storedRun.value().id;
    assumption.statement = "Energy is constant";
    assumption.confidence = 0.7;
    auto storedAssumption = runs.addAssumption(assumption);
    EXPECT_TRUE(storedAssumption.hasValue());
    DecisionAssumptionRecord invalid = assumption;
    invalid.confidence = 1.5;
    EXPECT_FALSE(runs.addAssumption(invalid).hasValue());
    DecisionAssumptionRecord empty = assumption;
    empty.statement.clear();
    EXPECT_FALSE(runs.addAssumption(empty).hasValue());

    auto assumptions = runs.listAssumptions(storedRun.value().id);
    EXPECT_TRUE(assumptions.hasValue());
    EXPECT_EQ(assumptions.value().size(), std::size_t{1});

    DecisionResultRecord result;
    result.runId = storedRun.value().id;
    result.optionLabel = "Write report";
    result.score = 0.8;
    auto storedResult = results.insert(result);
    EXPECT_TRUE(storedResult.hasValue());

    DecisionExplanationRecord explanation;
    explanation.resultId = storedResult.value().id;
    explanation.factor = "deadline";
    explanation.contribution = 0.4;
    explanation.explanation = "Due tomorrow";
    auto storedExplanation = results.addExplanation(explanation);
    EXPECT_TRUE(storedExplanation.hasValue());
    DecisionExplanationRecord noFactor = explanation;
    noFactor.factor.clear();
    EXPECT_FALSE(results.addExplanation(noFactor).hasValue());

    auto explanations = results.listExplanations(storedResult.value().id);
    EXPECT_TRUE(explanations.hasValue());
    EXPECT_EQ(explanations.value().size(), std::size_t{1});

    EXPECT_TRUE(runs.remove(storedRun.value().id).ok());
    auto assumptionsAfter = runs.listAssumptions(storedRun.value().id);
    EXPECT_TRUE(assumptionsAfter.hasValue());
    EXPECT_EQ(assumptionsAfter.value().size(), std::size_t{0});
    auto explanationsAfter = results.listExplanations(storedResult.value().id);
    EXPECT_TRUE(explanationsAfter.hasValue());
    EXPECT_EQ(explanationsAfter.value().size(), std::size_t{0});
}
