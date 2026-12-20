#include "TestHarness.h"
#include "TestSupport.h"

#include "Responsibilities/Dependencies.h"

#include <chrono>
#include <map>

using namespace equilorien::responsibilities;
namespace core = equilorien::core;
using equilorien::testing::dependencyId;
using equilorien::testing::minutes;
using equilorien::testing::responsibilityId;

namespace {

core::Instant at(double minutesFromNow)
{
    return core::Instant{} + std::chrono::seconds(static_cast<long long>(minutesFromNow * 60.0));
}

Dependency edge(const ResponsibilityId& from, const ResponsibilityId& to,
                DependencyType type = DependencyType::FinishToStart,
                std::optional<core::Duration> maximumLag = std::nullopt)
{
    Dependency dependency;
    dependency.id = dependencyId("d1");
    dependency.prerequisite = from;
    dependency.dependent = to;
    dependency.type = type;
    dependency.maximumLag = maximumLag;
    return dependency;
}

using Timings = std::map<ResponsibilityId, DependencyTiming>;

} // namespace

TEST(DependencyLagIsMeasuredBetweenTheRightEvents)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    const Dependency finishToStart = edge(a, b, DependencyType::FinishToStart);
    const DependencyTiming prerequisite{at(0), at(30)};
    const DependencyTiming dependent{at(50), at(90)};
    EXPECT_EQ(actualDependencyLag(finishToStart, prerequisite, dependent)->minutes(), 20.0);

    const Dependency startToStart = edge(a, b, DependencyType::StartToStart);
    EXPECT_EQ(actualDependencyLag(startToStart, prerequisite, dependent)->minutes(), 50.0);

    const Dependency finishToFinish = edge(a, b, DependencyType::FinishToFinish);
    EXPECT_EQ(actualDependencyLag(finishToFinish, prerequisite, dependent)->minutes(), 60.0);

    const Dependency shared = edge(a, b, DependencyType::SharedResource);
    EXPECT_FALSE(actualDependencyLag(shared, prerequisite, dependent).has_value());

    const DependencyTiming missingFinish{at(0), std::nullopt};
    EXPECT_FALSE(actualDependencyLag(finishToStart, missingFinish, dependent).has_value());
}

TEST(DependencyMaximumLagIsEnforced)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    DependencyGraph graph;
    EXPECT_TRUE(graph.add(edge(a, b, DependencyType::FinishToStart, minutes(30))).ok());

    Timings timings{
        {a, {at(0), at(10)}},
        {b, {at(40), at(60)}},
    };
    // Exactly at the maximum is allowed.
    EXPECT_TRUE(graph.maximumLagViolations(timings).empty());

    timings[b].startedAt = at(41);
    auto violations = graph.maximumLagViolations(timings);
    EXPECT_EQ(violations.size(), std::size_t{1});
    if (!violations.empty()) {
        EXPECT_EQ(violations.front().actualLag.minutes(), 31.0);
        EXPECT_EQ(violations.front().maximumLag.minutes(), 30.0);
    }

    timings[b].startedAt = at(35);
    EXPECT_TRUE(graph.maximumLagViolations(timings).empty());

    // Missing timestamps are not assumed compliant, they are simply unknown.
    timings[b].startedAt = std::nullopt;
    EXPECT_TRUE(graph.maximumLagViolations(timings).empty());
}

TEST(DependencyMaximumLagOnlyAppliesToOrderingEdges)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    DependencyGraph graph;
    EXPECT_TRUE(graph.add(edge(a, b, DependencyType::SharedResource, minutes(5))).ok());
    Timings timings{{a, {at(0), at(10)}}, {b, {at(90), at(100)}}};
    EXPECT_TRUE(graph.maximumLagViolations(timings).empty());
}

TEST(DependencyCheckMaximumLag)
{
    Dependency dependency = edge(responsibilityId("a"), responsibilityId("b"),
                                 DependencyType::FinishToStart, minutes(15));
    EXPECT_TRUE(checkMaximumLag(dependency, minutes(15)).ok());
    EXPECT_TRUE(checkMaximumLag(dependency, minutes(0)).ok());
    EXPECT_TRUE(checkMaximumLag(dependency, minutes(-5)).ok()); // dependent started earlier
    EXPECT_FALSE(checkMaximumLag(dependency, minutes(16)).ok());

    dependency.maximumLag = std::nullopt;
    EXPECT_TRUE(checkMaximumLag(dependency, minutes(1000)).ok());
}
