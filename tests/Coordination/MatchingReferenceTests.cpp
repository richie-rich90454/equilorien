// Differential and ordering properties for coordination optimisers.
//
// The min-cost matching is compared with exhaustive assignment on small random
// instances, and the fairness rankings are checked for objective consistency.

#include "TestHarness.h"

#include "Coordination/Fairness.h"
#include "Coordination/Ids.h"
#include "Coordination/Matching.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::coordination;

namespace {

class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return state_ >> 33;
    }

    int range(int low, int high) { return low + static_cast<int>(next() % static_cast<std::uint64_t>(high - low + 1)); }

private:
    std::uint64_t state_;
};

struct Reference {
    int cardinality{-1};
    long long cost{0};
};

// Exhaustive assignment: maximise cardinality first, then minimise cost.
Reference bruteForce(const MatchingProblem& problem)
{
    Reference best{0, 0};
    std::vector<int> load(static_cast<std::size_t>(problem.rightCount), 0);

    auto capacityOf = [&problem](int right) {
        return problem.rightCapacity.empty() ? 1 : problem.rightCapacity[static_cast<std::size_t>(right)];
    };

    std::function<void(int, int, long long)> visit = [&](int left, int cardinality, long long cost) {
        if (left == problem.leftCount) {
            if (cardinality > best.cardinality || (cardinality == best.cardinality && cost < best.cost)) {
                best = Reference{cardinality, cost};
            }
            return;
        }
        // Leave this left item unmatched.
        visit(left + 1, cardinality, cost);
        for (int right = 0; right < problem.rightCount; ++right) {
            if (load[static_cast<std::size_t>(right)] >= capacityOf(right) || !problem.eligible(left, right)) {
                continue;
            }
            ++load[static_cast<std::size_t>(right)];
            visit(left + 1, cardinality + 1, cost + problem.costAt(left, right));
            --load[static_cast<std::size_t>(right)];
        }
    };
    visit(0, 0, 0);
    return best;
}

} // namespace

TEST(matching_matches_brute_force_assignment)
{
    Rng rng{0x3A7C};
    for (int instance = 0; instance < 250; ++instance) {
        MatchingProblem problem;
        problem.leftCount = rng.range(1, 4);
        problem.rightCount = rng.range(1, 3);
        const bool withCapacity = rng.range(0, 1) == 1;
        for (int right = 0; right < problem.rightCount; ++right) {
            problem.rightCapacity.push_back(withCapacity ? rng.range(1, 2) : 1);
        }
        for (int left = 0; left < problem.leftCount; ++left) {
            for (int right = 0; right < problem.rightCount; ++right) {
                const bool ineligible = rng.range(0, 4) == 0;
                problem.cost.push_back(ineligible ? MatchingProblem::kIneligible : rng.range(-5, 20));
            }
        }

        const MatchingResult result = solveMinCostMatching(problem);
        const Reference reference = bruteForce(problem);

        int matched = 0;
        for (const int right : result.assignment) {
            if (right >= 0) {
                ++matched;
            }
        }
        EXPECT_EQ(matched, reference.cardinality);
        if (reference.cardinality > 0) {
            EXPECT_TRUE(result.optimal);
            EXPECT_EQ(result.cost, reference.cost);
            EXPECT_TRUE(result.status == (reference.cardinality == problem.leftCount
                                              ? core::SolverStatus::ProvenOptimal
                                              : core::SolverStatus::FeasibleWithBound));
        } else {
            EXPECT_TRUE(result.status == core::SolverStatus::Infeasible);
        }

        // The reported load agrees with the assignment.
        std::vector<int> expectedLoad(static_cast<std::size_t>(problem.rightCount), 0);
        for (const int right : result.assignment) {
            if (right >= 0) {
                ++expectedLoad[static_cast<std::size_t>(right)];
            }
        }
        EXPECT_EQ(result.rightLoad, expectedLoad);

        // Determinism.
        const MatchingResult again = solveMinCostMatching(problem);
        EXPECT_EQ(again.assignment, result.assignment);
        EXPECT_EQ(again.cost, result.cost);
    }
}

TEST(fairness_ranking_is_consistent_with_the_objective)
{
    Rng rng{0xFA1};
    for (int instance = 0; instance < 100; ++instance) {
        std::vector<FairnessOption> options;
        std::map<ParticipantId, double> history;
        const int participants = rng.range(1, 4);
        for (int p = 0; p < participants; ++p) {
            history[participantId("p" + std::to_string(p))] = static_cast<double>(rng.range(0, 10));
        }
        for (int o = 0; o < rng.range(1, 5); ++o) {
            FairnessOption option;
            option.id = "option-" + std::to_string(o);
            for (int p = 0; p < participants; ++p) {
                if (rng.range(0, 1) == 0) {
                    option.burdenDelta[participantId("p" + std::to_string(p))] =
                        static_cast<double>(rng.range(0, 10)) / 2.0;
                }
            }
            options.push_back(std::move(option));
        }

        for (const FairnessObjective objective :
             {FairnessObjective::MinMax, FairnessObjective::MinSum, FairnessObjective::MinInequality}) {
            const std::vector<FairnessEvaluation> ranked = rankFairnessOptions(options, history, objective);
            EXPECT_EQ(ranked.size(), options.size());
            for (std::size_t i = 1; i < ranked.size(); ++i) {
                EXPECT_TRUE(ranked[i - 1].objectiveValue <= ranked[i].objectiveValue);
            }
            const std::optional<FairnessEvaluation> chosen = chooseFairnessOption(options, history, objective);
            EXPECT_TRUE(chosen.has_value());
            if (chosen && !ranked.empty()) {
                EXPECT_EQ(chosen->optionId, ranked.front().optionId);
            }
            for (const FairnessEvaluation& evaluation : ranked) {
                switch (objective) {
                case FairnessObjective::MinMax:
                    EXPECT_NEAR(evaluation.objectiveValue, evaluation.maximumBurden, 1e-12);
                    break;
                case FairnessObjective::MinSum:
                    EXPECT_NEAR(evaluation.objectiveValue, evaluation.totalBurden, 1e-12);
                    break;
                case FairnessObjective::MinInequality:
                    EXPECT_NEAR(evaluation.objectiveValue, evaluation.inequality, 1e-12);
                    break;
                }
            }
        }
    }
}
