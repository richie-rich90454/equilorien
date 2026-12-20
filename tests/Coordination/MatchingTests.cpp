#include "TestHarness.h"

#include "Coordination/Matching.h"

using namespace equilorien::coordination;
namespace core = equilorien::core;

TEST(matching_finds_global_optimum_not_greedy)
{
    MatchingProblem problem;
    problem.leftCount = 2;
    problem.rightCount = 2;
    // Greedy by cheapest edge would take (0,0)=0 and then (1,1)=5, total 5.
    // The global optimum is (0,1)=1 and (1,0)=0, total 1.
    problem.cost = {0, 1,
                    0, 5};

    const MatchingResult result = solveMinCostMatching(problem);
    EXPECT_TRUE(result.optimal);
    EXPECT_EQ(result.status, core::SolverStatus::ProvenOptimal);
    EXPECT_EQ(result.cost, 1);
    EXPECT_EQ(result.assignment[0], 1);
    EXPECT_EQ(result.assignment[1], 0);
}

TEST(matching_respects_right_capacity)
{
    MatchingProblem problem;
    problem.leftCount = 2;
    problem.rightCount = 1;
    problem.cost = {0, 1};
    problem.rightCapacity = {2};

    const MatchingResult both = solveMinCostMatching(problem);
    EXPECT_EQ(both.assignment.size(), 2u);
    EXPECT_EQ(both.assignment[0], 0);
    EXPECT_EQ(both.assignment[1], 0);
    EXPECT_EQ(both.rightLoad[0], 2);

    problem.rightCapacity = {1};
    const MatchingResult one = solveMinCostMatching(problem);
    EXPECT_TRUE(one.optimal);
    EXPECT_EQ(one.status, core::SolverStatus::FeasibleWithBound);
    int matched = 0;
    for (const int right : one.assignment) {
        if (right >= 0) {
            ++matched;
        }
    }
    EXPECT_EQ(matched, 1);
}

TEST(matching_ineligible_pairs_and_infeasibility)
{
    MatchingProblem problem;
    problem.leftCount = 1;
    problem.rightCount = 1;
    problem.cost = {MatchingProblem::kIneligible};

    const MatchingResult none = solveMinCostMatching(problem);
    EXPECT_EQ(none.status, core::SolverStatus::Infeasible);
    EXPECT_EQ(none.assignment[0], -1);
}

TEST(min_cost_flow_reports_cost_and_respects_budget)
{
    MinCostFlow network(4);
    const int a = network.addEdge(0, 1, 1, 1);
    const int b = network.addEdge(0, 2, 1, 1);
    const int c = network.addEdge(1, 3, 1, 0);
    const int d = network.addEdge(2, 3, 1, 5);

    const FlowResult solved = network.solve(0, 3, 2);
    EXPECT_EQ(solved.flow, 2);
    EXPECT_EQ(solved.cost, 7); // 1+0 and 1+5
    EXPECT_TRUE(solved.optimal);
    EXPECT_EQ(solved.flowPerEdge[a], 1);
    EXPECT_EQ(solved.flowPerEdge[b], 1);
    EXPECT_EQ(solved.flowPerEdge[c], 1);
    EXPECT_EQ(solved.flowPerEdge[d], 1);

    FlowBudget budget;
    budget.maxAugmentations = 1;
    const FlowResult limited = network.solve(0, 3, 2, budget);
    EXPECT_EQ(limited.flow, 1);
    EXPECT_FALSE(limited.optimal);
    EXPECT_EQ(limited.status, core::SolverStatus::FeasibleWithBound);
}

TEST(matching_is_deterministic)
{
    MatchingProblem problem;
    problem.leftCount = 3;
    problem.rightCount = 3;
    problem.cost = {2, 2, 9,
                    2, 2, 9,
                    9, 9, 1};
    const MatchingResult first = solveMinCostMatching(problem);
    const MatchingResult second = solveMinCostMatching(problem);
    EXPECT_EQ(first.assignment, second.assignment);
    EXPECT_EQ(first.cost, second.cost);
    EXPECT_EQ(first.cost, 5);
}
