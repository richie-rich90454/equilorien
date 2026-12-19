#include "TestHarness.h"

#include "Projects/ProjectAnalysis.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace equilorien::projects;
namespace core = equilorien::core;

namespace {

core::Duration minutes(double value)
{
    return core::Duration::fromMinutes(value);
}

ProjectId projectId(std::string value)
{
    return ProjectId(std::move(value));
}

Milestone milestone(std::string id, double progress, double plannedMinutes, double remainingMinutes,
                    std::vector<std::string> predecessors = {})
{
    Milestone result;
    result.id = std::move(id);
    result.name = result.id;
    result.progressFraction = progress;
    result.plannedEffort = minutes(plannedMinutes);
    result.remainingEffort = minutes(remainingMinutes);
    result.predecessorIds = std::move(predecessors);
    return result;
}

Project emptyProject()
{
    Project project;
    project.id = projectId("p1");
    project.name = "Test project";
    return project;
}

} // namespace

TEST(ProjectProgressRollupIsEffortWeighted)
{
    Project project = emptyProject();
    project.milestones = {
        milestone("M1", 1.0, 120, 30),
        milestone("M2", 0.5, 120, 10),
        milestone("M3", 0.5, 240, 60),
    };
    project.milestones[2].curve = MilestoneCurve{0.8, 1.0, 0.1, 1.0};

    const ProgressRollup rollup = rollupProgress(project);
    EXPECT_EQ(rollup.milestoneCount, 3);
    EXPECT_NEAR(rollup.effortWeightedFraction, 0.625, 1e-9);
    EXPECT_NEAR(rollup.unweightedFraction, 2.0 / 3.0, 1e-9);
    EXPECT_NEAR(rollup.utilityWeighted, 0.625, 1e-9);
    EXPECT_EQ(rollup.remainingEffort, minutes(100));
    EXPECT_EQ(rollup.milestonesAtThreshold, 1);
    EXPECT_FALSE(rollup.allMilestoneThresholdsReached);
}

TEST(ProjectProgressRollupWithoutMilestonesFallsBackToProjectEffort)
{
    Project project = emptyProject();
    project.remainingEffort = minutes(45);
    const ProgressRollup rollup = rollupProgress(project);
    EXPECT_EQ(rollup.milestoneCount, 0);
    EXPECT_EQ(rollup.remainingEffort, minutes(45));
    EXPECT_NEAR(rollup.effortWeightedFraction, 0.0, 1e-12);
    EXPECT_TRUE(rollup.allMilestoneThresholdsReached);
}

TEST(ProjectMilestoneNetworkCriticalPath)
{
    Project project = emptyProject();
    project.milestones = {
        milestone("M1", 0.0, 60, 60),
        milestone("M2", 0.0, 30, 30, {"M1"}),
        milestone("M3", 0.0, 45, 45, {"M1"}),
        milestone("M4", 0.0, 15, 15, {"M2", "M3"}),
    };

    const CpmResult network = milestoneNetwork(project);
    EXPECT_TRUE(network.status == CpmStatus::Ok);
    EXPECT_EQ(network.projectDuration, minutes(120));
    EXPECT_EQ(network.timings.at("M4").earliestStart, minutes(105));
    EXPECT_EQ(network.timings.at("M2").totalFloat, minutes(15));
    EXPECT_TRUE(network.timings.at("M1").critical);
    EXPECT_TRUE(network.timings.at("M3").critical);
    EXPECT_TRUE(network.timings.at("M4").critical);
    EXPECT_FALSE(network.timings.at("M2").critical);
    EXPECT_TRUE(network.scheduleIsGuaranteed);
}

TEST(ProjectMilestoneNetworkCycle)
{
    Project project = emptyProject();
    project.milestones = {
        milestone("A", 0.0, 10, 10, {"B"}),
        milestone("B", 0.0, 10, 10, {"A"}),
    };
    const CpmResult network = milestoneNetwork(project);
    EXPECT_TRUE(network.status == CpmStatus::Cycle);
    EXPECT_EQ(network.cycleNodes.size(), std::size_t{2});
}

TEST(ProjectMilestoneNetworkWithResourcesPresentsBounds)
{
    Project project = emptyProject();
    Milestone first = milestone("M1", 0.0, 30, 30);
    first.resourceIds = {"dev"};
    Milestone second = milestone("M2", 0.0, 30, 30);
    second.resourceIds = {"dev"};
    project.milestones = {first, second};
    project.requiredResources = {RequiredResource{"dev", "Developer", "person", 1.0}};

    const CpmResult network = milestoneNetwork(project);
    EXPECT_TRUE(network.status == CpmStatus::Ok);
    EXPECT_EQ(network.projectDuration, minutes(30));
    EXPECT_FALSE(network.scheduleIsGuaranteed);
    EXPECT_TRUE(network.resourceConstrainedUpperBound.has_value());
    if (network.resourceConstrainedUpperBound) {
        EXPECT_EQ(*network.resourceConstrainedUpperBound, minutes(60));
    }
}

TEST(ProjectMilestoneDependentImpact)
{
    Project project = emptyProject();
    project.milestones = {
        milestone("M1", 0.0, 20, 20),
        milestone("M2", 0.0, 30, 30, {"M1"}),
        milestone("M3", 0.0, 40, 40, {"M2"}),
        milestone("M4", 0.0, 10, 10, {"M1"}),
    };
    const CpmResult network = milestoneNetwork(project);

    const MilestoneImpact first = analyzeMilestoneImpact(project, "M1", network);
    EXPECT_EQ(first.directDependents, 2);
    EXPECT_EQ(first.affectedDependentCount, 3);
    EXPECT_EQ(first.affectedDependents,
        std::vector<std::string>({"M2", "M3", "M4"}));
    EXPECT_EQ(first.downstreamRemainingEffort, minutes(80));
    EXPECT_TRUE(first.onCriticalPath);
    EXPECT_EQ(first.criticalPathThroughMilestone,
        std::vector<std::string>({"M1", "M2", "M3"}));

    const MilestoneImpact leaf = analyzeMilestoneImpact(project, "M4", network);
    EXPECT_EQ(leaf.directDependents, 0);
    EXPECT_EQ(leaf.affectedDependentCount, 0);
    EXPECT_FALSE(leaf.onCriticalPath);
    EXPECT_TRUE(leaf.criticalPathThroughMilestone.empty());
}
