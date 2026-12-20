#include "Academics/Spacing.h"

#include "TestHarness.h"

#include <chrono>
#include <cmath>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

RetentionModel flatModel()
{
    RetentionModel model;
    model.sessionSetupMinutes = 0.0;
    model.switchingCostMinutes = 0.0;
    model.optimalSessionMinutes = 1000.0;
    model.fatigueAfterMinutes = 1000.0;
    model.spacingBenefit = 0.0;
    return model;
}

core::Instant at(double minutes)
{
    return core::Instant{} + std::chrono::seconds(static_cast<long long>(minutes * 60.0));
}

} // namespace

TEST(SpacingSessionOverheadAndFatigue)
{
    const RetentionModel model;
    const SessionBreakdown shortSession = analyzeSession(10.0, model);
    EXPECT_NEAR(shortSession.setupMinutes, 5.0, 1e-12);
    EXPECT_NEAR(shortSession.effectiveMinutes, 5.0, 1e-12);

    const SessionBreakdown longSession = analyzeSession(60.0, model);
    EXPECT_TRUE(longSession.effectiveMinutes > shortSession.effectiveMinutes);
    EXPECT_TRUE(longSession.efficiency < 1.0);
    // Six 10-minute sessions have much less effective time than one 60-minute one.
    EXPECT_TRUE(6.0 * shortSession.effectiveMinutes < longSession.effectiveMinutes);

    EXPECT_NEAR(analyzeSession(0.0, model).effectiveMinutes, 0.0, 1e-12);
}

TEST(SpacingSixShortSessionsAreNotOneLongSession)
{
    const RetentionModel model;
    const SpacingComparison comparison = compareMassedVsSpaced(60.0, 6, 24.0, model);
    EXPECT_FALSE(comparison.equivalent);
    EXPECT_TRUE(comparison.ratio < 1.0);
    EXPECT_TRUE(comparison.massedScore > comparison.spacedScore);
}

TEST(SpacingModelIsConfigurableNotALaw)
{
    const SpacingComparison comparison = compareMassedVsSpaced(60.0, 6, 24.0, flatModel());
    EXPECT_TRUE(comparison.equivalent);
    EXPECT_NEAR(comparison.ratio, 1.0, 1e-12);
}

TEST(SpacingRetentionDecaysAndReviewsHelp)
{
    const RetentionModel model;
    EXPECT_NEAR(retentionAfter(0.0, model), 1.0, 1e-12);
    EXPECT_NEAR(retentionAfter(168.0, model), std::exp(-1.0), 1e-9);
    EXPECT_TRUE(retentionAfter(168.0, model, 4) > retentionAfter(168.0, model, 0));
}

TEST(SpacingPlacesSessionsAcrossWindows)
{
    const RetentionModel model;
    const std::vector<core::Interval> windows = {
        core::Interval(at(0), at(30)),
        core::Interval(at(60), at(120)),
    };
    const auto placements = placeSessions(model, windows, 60.0);
    EXPECT_EQ(placements.size(), std::size_t{2});
    if (placements.size() == 2) {
        EXPECT_NEAR(placements[0].sessionMinutes, 30.0, 1e-9);
        EXPECT_NEAR(placements[1].sessionMinutes, 30.0, 1e-9);
        EXPECT_EQ(placements[0].window.begin(), at(0));
        EXPECT_EQ(placements[1].window.begin(), at(60));
    }

    const auto limited = placeSessions(model, windows, 100.0, 1);
    EXPECT_EQ(limited.size(), std::size_t{1});
}
