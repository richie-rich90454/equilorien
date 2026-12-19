#include "TestHarness.h"

#include "Projects/CriticalPath.h"

#include <set>
#include <string>
#include <vector>

using namespace equilorien::projects;
namespace core = equilorien::core;

namespace {

core::Duration minutes(double value)
{
    return core::Duration::fromMinutes(value);
}

std::vector<CpmActivity> knownNetwork()
{
    return {
        {"A", "A", minutes(3), {}, {}},
        {"B", "B", minutes(4), {"A"}, {}},
        {"C", "C", minutes(2), {"A"}, {}},
        {"D", "D", minutes(5), {"B", "C"}, {}},
        {"E", "E", minutes(1), {"D"}, {}},
    };
}

} // namespace

TEST(CpmKnownNetworkTimingsAndSlack)
{
    const CpmResult result = computeCriticalPath(knownNetwork());
    EXPECT_TRUE(result.status == CpmStatus::Ok);
    EXPECT_EQ(result.topologicalOrder.size(), std::size_t{5});
    EXPECT_EQ(result.projectDuration, minutes(13));

    EXPECT_EQ(result.timings.at("A").earliestStart, minutes(0));
    EXPECT_EQ(result.timings.at("A").earliestFinish, minutes(3));
    EXPECT_EQ(result.timings.at("B").earliestStart, minutes(3));
    EXPECT_EQ(result.timings.at("B").earliestFinish, minutes(7));
    EXPECT_EQ(result.timings.at("C").earliestFinish, minutes(5));
    EXPECT_EQ(result.timings.at("D").earliestStart, minutes(7));
    EXPECT_EQ(result.timings.at("D").earliestFinish, minutes(12));
    EXPECT_EQ(result.timings.at("E").earliestFinish, minutes(13));

    EXPECT_EQ(result.timings.at("A").totalFloat, minutes(0));
    EXPECT_EQ(result.timings.at("B").totalFloat, minutes(0));
    EXPECT_EQ(result.timings.at("C").totalFloat, minutes(2));
    EXPECT_EQ(result.timings.at("D").totalFloat, minutes(0));
    EXPECT_EQ(result.timings.at("E").totalFloat, minutes(0));

    EXPECT_TRUE(result.timings.at("A").critical);
    EXPECT_TRUE(result.timings.at("B").critical);
    EXPECT_FALSE(result.timings.at("C").critical);
    EXPECT_TRUE(result.timings.at("D").critical);
    EXPECT_TRUE(result.timings.at("E").critical);

    EXPECT_EQ(result.criticalPath,
        std::vector<std::string>({"A", "B", "D", "E"}));
}

TEST(CpmRejectsDuplicateAndUnknownActivities)
{
    const CpmResult duplicate = computeCriticalPath({
        {"A", "first", minutes(1), {}, {}},
        {"A", "second", minutes(1), {}, {}},
    });
    EXPECT_TRUE(duplicate.status == CpmStatus::DuplicateActivity);
    EXPECT_FALSE(duplicate.errorMessage.empty());

    const CpmResult unknown = computeCriticalPath({
        {"A", "A", minutes(1), {"ghost"}, {}},
    });
    EXPECT_TRUE(unknown.status == CpmStatus::UnknownPredecessor);
    EXPECT_FALSE(unknown.errorMessage.empty());
}

TEST(CpmCycleIsReportedWithNodes)
{
    const CpmResult result = computeCriticalPath({
        {"A", "A", minutes(1), {"B"}, {}},
        {"B", "B", minutes(1), {"A"}, {}},
    });
    EXPECT_TRUE(result.status == CpmStatus::Cycle);
    EXPECT_EQ(result.cycleNodes.size(), std::size_t{2});
    const std::set<std::string> nodes(result.cycleNodes.begin(), result.cycleNodes.end());
    EXPECT_TRUE(nodes.contains("A"));
    EXPECT_TRUE(nodes.contains("B"));
    EXPECT_TRUE(result.timings.empty());

    const CpmResult self = computeCriticalPath({
        {"A", "A", minutes(1), {"A"}, {}},
    });
    EXPECT_TRUE(self.status == CpmStatus::Cycle);
    EXPECT_EQ(self.cycleNodes.size(), std::size_t{1});
    EXPECT_EQ(self.cycleNodes.front(), std::string("A"));
}

TEST(CpmResourceConstraintsAreOnlyBounds)
{
    const std::vector<CpmActivity> parallel = {
        {"X", "X", minutes(4), {}, {"dev"}},
        {"Y", "Y", minutes(4), {}, {"dev"}},
    };

    CpmOptions options;
    options.resourceConstrained = true;
    const CpmResult constrained = computeCriticalPath(parallel, options);
    EXPECT_TRUE(constrained.status == CpmStatus::Ok);
    // CPM remains the precedence-based lower bound.
    EXPECT_EQ(constrained.projectDuration, minutes(4));
    EXPECT_FALSE(constrained.scheduleIsGuaranteed);
    EXPECT_TRUE(constrained.resourceConstrainedUpperBound.has_value());
    if (constrained.resourceConstrainedUpperBound) {
        EXPECT_EQ(*constrained.resourceConstrainedUpperBound, minutes(8));
    }
    EXPECT_FALSE(constrained.notes.empty());

    options.resourceCapacity["dev"] = 2.0;
    const CpmResult twoSlots = computeCriticalPath(parallel, options);
    EXPECT_TRUE(twoSlots.resourceConstrainedUpperBound.has_value());
    if (twoSlots.resourceConstrainedUpperBound) {
        EXPECT_EQ(*twoSlots.resourceConstrainedUpperBound, minutes(4));
    }
}

TEST(CpmCriticalPathThroughActivity)
{
    const CpmResult result = computeCriticalPath(knownNetwork());
    EXPECT_TRUE(criticalPathThrough(result, "C").empty());
    EXPECT_TRUE(criticalPathThrough(result, "missing").empty());
    EXPECT_EQ(criticalPathThrough(result, "B"),
        std::vector<std::string>({"A", "B", "D", "E"}));
}
