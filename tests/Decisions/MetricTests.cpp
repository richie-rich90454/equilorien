#include "Decisions/Metrics.h"
#include "TestHarness.h"

#include <set>
#include <string>

using namespace equilorien::decisions;

TEST(metric_registry_is_complete)
{
    const int count = static_cast<int>(MetricKind::CostOfChangingCommitments) + 1;
    EXPECT_EQ(metricRegistry().size(), static_cast<std::size_t>(count));

    std::set<std::string> ids;
    for (int i = 0; i < count; ++i) {
        const auto kind = static_cast<MetricKind>(i);
        const MetricDefinition* definition = findMetricDefinition(kind);
        EXPECT_TRUE(definition != nullptr);
        if (definition == nullptr) {
            continue;
        }
        EXPECT_EQ(definition->kind, kind);
        EXPECT_FALSE(definition->id.empty());
        EXPECT_FALSE(definition->label.empty());
        EXPECT_FALSE(definition->semanticType.empty());
        EXPECT_FALSE(definition->unit.empty());
        EXPECT_TRUE(ids.insert(definition->id).second);
    }
}

TEST(metric_semantic_types_are_not_interchangeable)
{
    std::set<std::string> types;
    for (const MetricDefinition& definition : metricRegistry()) {
        types.insert(definition.semanticType);
    }
    EXPECT_TRUE(types.size() >= 10);
    EXPECT_TRUE(types.count("score") == 0);

    const MetricDefinition* importance = findMetricDefinition(MetricKind::Importance);
    const MetricDefinition* urgency = findMetricDefinition(MetricKind::Urgency);
    EXPECT_TRUE(importance != nullptr);
    EXPECT_TRUE(urgency != nullptr);
    if (importance != nullptr && urgency != nullptr) {
        EXPECT_TRUE(importance->semanticType != urgency->semanticType);
    }

    // A balance is not a duration even though both are measured in minutes.
    const MetricDefinition* time = findMetricDefinition(MetricKind::EstimatedTime);
    const MetricDefinition* slack = findMetricDefinition(MetricKind::TimeSlack);
    EXPECT_TRUE(time != nullptr);
    EXPECT_TRUE(slack != nullptr);
    if (time != nullptr && slack != nullptr) {
        EXPECT_EQ(time->semanticType, "duration");
        EXPECT_TRUE(time->semanticType != slack->semanticType);
    }

    EXPECT_TRUE(isComparableAcrossDomains(MetricKind::EstimatedTime));
    EXPECT_FALSE(isComparableAcrossDomains(MetricKind::Urgency));
}
