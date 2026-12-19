#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/Fairness.h"

#include <map>
#include <string>
#include <vector>

using namespace equilorien::coordination;

TEST(fairness_min_max_and_min_sum_can_choose_different_schedules)
{
    const auto ana = participantId("ana");
    const auto bo = participantId("bo");
    std::map<ParticipantId, double> history;
    history[ana] = 10.0;
    history[bo] = 0.0;

    std::vector<FairnessOption> options{
        FairnessOption{"X", "small maximum", {{ana, 1.0}, {bo, 5.0}}},
        FairnessOption{"Y", "small total", {{ana, 4.0}, {bo, 1.0}}},
    };

    const auto minMax = chooseFairnessOption(options, history, FairnessObjective::MinMax);
    const auto minSum = chooseFairnessOption(options, history, FairnessObjective::MinSum);
    EXPECT_TRUE(minMax.has_value());
    EXPECT_TRUE(minSum.has_value());
    if (minMax) {
        EXPECT_EQ(minMax->optionId, std::string("X"));
        EXPECT_NEAR(minMax->maximumBurden, 11.0, 0.001);
    }
    if (minSum) {
        EXPECT_EQ(minSum->optionId, std::string("Y"));
        EXPECT_NEAR(minSum->totalBurden, 15.0, 0.001);
    }

    const auto minInequality = chooseFairnessOption(options, history, FairnessObjective::MinInequality);
    EXPECT_TRUE(minInequality.has_value());
    if (minInequality) {
        EXPECT_EQ(minInequality->optionId, std::string("X"));
    }

    const auto explanation = explainFairnessChoice(rankFairnessOptions(options, history, FairnessObjective::MinMax),
                                                   FairnessObjective::MinMax);
    EXPECT_TRUE(explanation.find("min-max") != std::string::npos);
}

TEST(fairness_recurring_inconvenience_can_flip_between_objectives)
{
    const auto ana = participantId("ana");
    const auto bo = participantId("bo");
    const auto cleo = participantId("cleo");
    std::map<ParticipantId, double> history;
    history[ana] = 8.0;

    // Burdens come only from declared availability states.
    const double inconvenient = declaredStateBurden(AvailabilityState::Inconvenient);
    const double available = declaredStateBurden(AvailabilityState::Available);
    const double preferred = declaredStateBurden(AvailabilityState::Preferred);

    std::vector<FairnessOption> options{
        FairnessOption{"slot-X", "Ana inconvenienced", {{ana, inconvenient}, {bo, available}, {cleo, preferred}}},
        FairnessOption{"slot-Y", "Bo and Cleo inconvenienced",
                       {{ana, available}, {bo, inconvenient}, {cleo, inconvenient}}},
    };

    const auto minMax = chooseFairnessOption(options, history, FairnessObjective::MinMax);
    const auto minSum = chooseFairnessOption(options, history, FairnessObjective::MinSum);
    EXPECT_TRUE(minMax.has_value());
    EXPECT_TRUE(minSum.has_value());
    if (minMax) {
        EXPECT_EQ(minMax->optionId, std::string("slot-Y"));
    }
    if (minSum) {
        EXPECT_EQ(minSum->optionId, std::string("slot-X"));
    }
}

TEST(fairness_rotates_through_repeated_meetings)
{
    const auto ana = participantId("ana");
    const auto bo = participantId("bo");
    std::map<ParticipantId, double> history;
    const std::vector<FairnessOption> options{
        FairnessOption{"ana-leads", "Ana runs it", {{ana, 1.0}}},
        FairnessOption{"bo-leads", "Bo runs it", {{bo, 1.0}}},
    };

    std::vector<std::string> chosen;
    for (int round = 0; round < 4; ++round) {
        const auto choice = chooseFairnessOption(options, history, FairnessObjective::MinMax);
        EXPECT_TRUE(choice.has_value());
        if (!choice) {
            break;
        }
        chosen.push_back(choice->optionId);
        history = choice->resultingBurden;
    }
    EXPECT_EQ(chosen.size(), 4u);
    if (chosen.size() == 4) {
        EXPECT_EQ(chosen[0], std::string("ana-leads"));
        EXPECT_EQ(chosen[1], std::string("bo-leads"));
        EXPECT_EQ(chosen[2], std::string("ana-leads"));
        EXPECT_EQ(chosen[3], std::string("bo-leads"));
    }
}

TEST(fairness_respects_a_per_participant_maximum_burden)
{
    const auto ana = participantId("ana");
    const auto bo = participantId("bo");
    std::map<ParticipantId, double> history;
    history[ana] = 10.0;
    const std::vector<FairnessOption> options{
        FairnessOption{"small-total-but-over-limit", "", {{ana, 1.0}}},
        FairnessOption{"slightly-larger-total-but-safe", "", {{bo, 2.0}}},
    };

    const auto uncapped = chooseFairnessOption(options, history, FairnessObjective::MinSum);
    EXPECT_TRUE(uncapped.has_value());
    if (uncapped) {
        EXPECT_EQ(uncapped->optionId, std::string("small-total-but-over-limit"));
    }

    const BurdenLimits limits{{ana, 10.0}};
    const auto capped = chooseFairnessOption(options, history, FairnessObjective::MinSum, limits);
    EXPECT_TRUE(capped.has_value());
    if (capped) {
        EXPECT_EQ(capped->optionId, std::string("slightly-larger-total-but-safe"));
    }
}
