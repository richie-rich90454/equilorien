#include "TestHarness.h"
#include "TestSupport.h"

#include "Responsibilities/Dependencies.h"

#include <map>
#include <string>

using namespace equilorien::responsibilities;
namespace core = equilorien::core;
using equilorien::testing::dependencyId;
using equilorien::testing::minutes;
using equilorien::testing::responsibilityId;

namespace {

Dependency edge(const std::string& id, const ResponsibilityId& from, const ResponsibilityId& to,
                DependencyType type = DependencyType::FinishToStart, bool hard = true)
{
    Dependency dependency;
    dependency.id = dependencyId(id);
    dependency.prerequisite = from;
    dependency.dependent = to;
    dependency.type = type;
    dependency.hard = hard;
    return dependency;
}

using States = std::map<ResponsibilityId, LifecycleState>;

} // namespace

TEST(DependencyAddValidatesLocalInvariants)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    DependencyGraph graph;
    EXPECT_FALSE(graph.add(edge("self", a, a)).ok());

    Dependency empty;
    empty.id = dependencyId("empty");
    EXPECT_FALSE(graph.add(empty).ok());

    EXPECT_TRUE(graph.add(edge("ab", a, b)).ok());
    EXPECT_FALSE(graph.add(edge("ab", a, b)).ok()); // duplicate id

    Dependency negative = edge("negative", a, b);
    negative.minimumLag = minutes(-5);
    EXPECT_FALSE(graph.add(negative).ok());

    Dependency badMax = edge("bad-max", a, b);
    badMax.minimumLag = minutes(10);
    badMax.maximumLag = minutes(5);
    EXPECT_FALSE(graph.add(badMax).ok());

    Dependency ordered = edge("ordered", a, b);
    ordered.minimumLag = minutes(5);
    ordered.maximumLag = minutes(15);
    EXPECT_TRUE(graph.add(ordered).ok());

    EXPECT_EQ(graph.dependencies().size(), std::size_t{2});
    EXPECT_EQ(graph.find(dependencyId("ab"))->minimumLag, core::Duration::zero());
    EXPECT_TRUE(graph.find(dependencyId("nope")) == nullptr);

    EXPECT_EQ(graph.outgoing(a).size(), std::size_t{2});
    EXPECT_EQ(graph.incoming(b).size(), std::size_t{2});
    EXPECT_TRUE(graph.remove(dependencyId("ab")));
    EXPECT_FALSE(graph.remove(dependencyId("ab")));
    EXPECT_EQ(graph.dependencies().size(), std::size_t{1});
}

TEST(DependencyOrderingCycleIsImpossible)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    DependencyGraph graph;
    EXPECT_TRUE(graph.add(edge("ab", a, b, DependencyType::FinishToStart)).ok());
    EXPECT_TRUE(graph.add(edge("ba", b, a, DependencyType::FinishToStart)).ok());

    EXPECT_TRUE(graph.hasImpossibleOrderingCycle());
    const std::optional<DependencyCycle> cycle = graph.firstImpossibleCycle();
    EXPECT_TRUE(cycle.has_value());
    if (cycle) {
        EXPECT_TRUE(cycle->impossibleOrderingCycle);
        EXPECT_EQ(cycle->nodes.size(), std::size_t{2});
        EXPECT_EQ(cycle->edgeTypes.size(), std::size_t{2});
    }
    const std::vector<DependencyCycle> cycles = graph.findCycles();
    EXPECT_EQ(cycles.size(), std::size_t{1});
}

TEST(DependencySharedResourceCycleIsValidAssociation)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    DependencyGraph graph;
    EXPECT_TRUE(graph.add(edge("ab", a, b, DependencyType::SharedResource)).ok());
    EXPECT_TRUE(graph.add(edge("ba", b, a, DependencyType::SharedResource)).ok());

    EXPECT_FALSE(graph.hasImpossibleOrderingCycle());
    const std::vector<DependencyCycle> cycles = graph.findCycles();
    EXPECT_EQ(cycles.size(), std::size_t{1});
    if (!cycles.empty()) {
        EXPECT_FALSE(cycles.front().impossibleOrderingCycle);
    }
}

TEST(DependencyMixedCycleIsNotAnOrderingCycle)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    DependencyGraph graph;
    EXPECT_TRUE(graph.add(edge("ab", a, b, DependencyType::FinishToStart)).ok());
    EXPECT_TRUE(graph.add(edge("ba", b, a, DependencyType::MutuallyExclusive)).ok());

    EXPECT_FALSE(graph.hasImpossibleOrderingCycle());
    const std::vector<DependencyCycle> cycles = graph.findCycles();
    EXPECT_EQ(cycles.size(), std::size_t{1});
    if (!cycles.empty()) {
        EXPECT_FALSE(cycles.front().impossibleOrderingCycle);
    }
}

TEST(DependencyThreeNodeCycleDetected)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");
    const ResponsibilityId c = responsibilityId("c");

    DependencyGraph graph;
    EXPECT_TRUE(graph.add(edge("ab", a, b, DependencyType::SoftPrerequisite)).ok());
    EXPECT_TRUE(graph.add(edge("bc", b, c, DependencyType::SoftPrerequisite)).ok());
    EXPECT_TRUE(graph.add(edge("ca", c, a, DependencyType::SoftPrerequisite)).ok());

    EXPECT_TRUE(graph.hasImpossibleOrderingCycle());
    const auto cycle = graph.firstImpossibleCycle();
    EXPECT_TRUE(cycle.has_value());
    if (cycle) {
        EXPECT_EQ(cycle->nodes.size(), std::size_t{3});
    }
}

TEST(DependencyBlockedStatePropagates)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");
    const ResponsibilityId c = responsibilityId("c");

    DependencyGraph graph;
    EXPECT_TRUE(graph.add(edge("ab", a, b)).ok());
    EXPECT_TRUE(graph.add(edge("bc", b, c)).ok());

    States states{{a, LifecycleState::Inbox}, {b, LifecycleState::Active}, {c, LifecycleState::Active}};
    const auto blocked = graph.blockedStates(states);
    EXPECT_TRUE(blocked.at(b).blocked);
    EXPECT_EQ(blocked.at(b).directBlockers.size(), std::size_t{1});
    EXPECT_EQ(blocked.at(b).unresolvedRoots.front(), a);
    EXPECT_TRUE(blocked.at(c).blocked);
    // The root cause is reported, not just the direct blocker.
    EXPECT_EQ(blocked.at(c).unresolvedRoots.size(), std::size_t{1});
    EXPECT_EQ(blocked.at(c).unresolvedRoots.front(), a);
    EXPECT_FALSE(graph.canReceiveWorkSession(b, states));
    EXPECT_FALSE(graph.canReceiveWorkSession(c, states));

    states[a] = LifecycleState::Completed;
    const auto afterA = graph.blockedStates(states);
    EXPECT_FALSE(afterA.at(b).blocked);
    EXPECT_TRUE(afterA.at(c).blocked);
    EXPECT_EQ(afterA.at(c).unresolvedRoots.front(), b);
    EXPECT_TRUE(graph.canReceiveWorkSession(b, states));
    EXPECT_FALSE(graph.canReceiveWorkSession(c, states));

    states[b] = LifecycleState::Completed;
    EXPECT_TRUE(graph.canReceiveWorkSession(c, states));
}

TEST(DependencyBlockedNeverReceivesSession)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    DependencyGraph graph;
    EXPECT_TRUE(graph.add(edge("ab", a, b)).ok());

    States states{{a, LifecycleState::Inbox}, {b, LifecycleState::InProgress}};
    EXPECT_FALSE(graph.canReceiveWorkSession(b, states));

    states[b] = LifecycleState::Blocked;
    EXPECT_FALSE(graph.canReceiveWorkSession(b, states));

    states[b] = LifecycleState::Active;
    EXPECT_FALSE(graph.canReceiveWorkSession(b, states)); // still blocked by a

    states[a] = LifecycleState::Submitted; // submitted is resolved even if not graded
    EXPECT_TRUE(graph.canReceiveWorkSession(b, states));

    DependencyGraph independent;
    const ResponsibilityId solo = responsibilityId("solo");
    States soloStates{{solo, LifecycleState::Active}};
    EXPECT_TRUE(independent.canReceiveWorkSession(solo, soloStates));
}

TEST(DependencySemanticsByType)
{
    const ResponsibilityId a = responsibilityId("a");
    const ResponsibilityId b = responsibilityId("b");

    // Soft (non-hard) prerequisite does not block.
    DependencyGraph soft;
    EXPECT_TRUE(soft.add(edge("ab", a, b, DependencyType::SoftPrerequisite, false)).ok());
    States states{{a, LifecycleState::Inbox}, {b, LifecycleState::Active}};
    EXPECT_FALSE(soft.blockedStates(states).at(b).blocked);

    // Start-to-start requires the prerequisite to have started.
    DependencyGraph startToStart;
    EXPECT_TRUE(startToStart.add(edge("ab", a, b, DependencyType::StartToStart)).ok());
    EXPECT_TRUE(startToStart.blockedStates(states).at(b).blocked);
    states[a] = LifecycleState::InProgress;
    EXPECT_FALSE(startToStart.blockedStates(states).at(b).blocked);

    // Finish-to-finish constrains completion, not the start of work.
    DependencyGraph finishToFinish;
    EXPECT_TRUE(finishToFinish.add(edge("ab", a, b, DependencyType::FinishToFinish)).ok());
    states[a] = LifecycleState::Inbox;
    EXPECT_FALSE(finishToFinish.blockedStates(states).at(b).blocked);

    // Shared resource never blocks work by itself.
    DependencyGraph shared;
    EXPECT_TRUE(shared.add(edge("ab", a, b, DependencyType::SharedResource)).ok());
    EXPECT_FALSE(shared.blockedStates(states).at(b).blocked);
}
