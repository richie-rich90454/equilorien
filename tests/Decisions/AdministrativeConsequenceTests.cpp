#include "Decisions/AdministrativeConsequences.h"

#include "TestHarness.h"

#include <chrono>

using namespace equilorien;
using namespace equilorien::decisions;

namespace {

core::Instant at(std::int64_t hours)
{
    return core::Instant(std::chrono::hours(hours));
}

} // namespace

TEST(administrativeLeadTimeCombinesDocumentsApprovalsAndWork)
{
    AdministrativeConsequenceModel model;
    model.deadline = at(100);
    model.actualWorkEffort = core::Duration::fromMinutes(5);
    model.externalProcessingTime = core::Duration::fromMinutes(120);
    model.requiredDocuments = {{"d1", "permission form", DocumentState::Available, std::nullopt},
                               {"d2", "transcript", DocumentState::Required, at(10)}};
    model.approvalChain = {{"a1", "advisor", ApprovalState::Pending, core::Duration::fromMinutes(60), true},
                           {"a2", "director", ApprovalState::Granted, core::Duration::fromMinutes(240), true}};

    const core::Duration lead = requiredLeadTime(model, at(0));
    // Latest document readiness (10 h) + pending approval (1 h) + own work (5 min).
    EXPECT_EQ(lead, core::Duration::fromMinutes(10 * 60 + 60 + 5));
}

TEST(administrativeGrantedApprovalsCostNothing)
{
    AdministrativeConsequenceModel model;
    model.deadline = at(100);
    model.approvalChain = {{"a1", "advisor", ApprovalState::Granted, core::Duration::fromMinutes(90), true},
                           {"a2", "director", ApprovalState::NotRequired, core::Duration::fromMinutes(90), true}};
    EXPECT_TRUE(requiredLeadTime(model, at(0)).isZero());
}

TEST(administrativeUnknownDocumentIsUnknownNotZero)
{
    AdministrativeConsequenceModel model;
    model.deadline = at(10);
    model.actualWorkEffort = core::Duration::fromMinutes(5);
    model.requiredDocuments = {{"d1", "signed form", DocumentState::Unknown, std::nullopt}};

    const AdministrativeReadiness readiness = evaluateAdministrativeObligation(model, at(0));
    EXPECT_TRUE(readiness.status == AdministrativeStatus::Unknown);
    EXPECT_TRUE(readiness.availability == core::Availability::Unknown);
    EXPECT_FALSE(readiness.earliestSubmission.has_value());
    EXPECT_EQ(readiness.missingDocuments.size(), 1u);
}

TEST(administrativeImpossibleWhenLeadExceedsDeadline)
{
    AdministrativeConsequenceModel model;
    model.deadline = at(1);
    model.actualWorkEffort = core::Duration::fromMinutes(90);

    const AdministrativeReadiness readiness = evaluateAdministrativeObligation(model, at(0));
    EXPECT_TRUE(readiness.status == AdministrativeStatus::Impossible);
    EXPECT_TRUE(readiness.availability == core::Availability::Known);
}

TEST(administrativeNeedsActionNowWhenSlackIsGone)
{
    AdministrativeConsequenceModel model;
    model.deadline = at(1);
    model.actualWorkEffort = core::Duration::fromMinutes(30);

    // 30 minutes of work left and exactly 30 minutes until the deadline.
    const AdministrativeReadiness readiness = evaluateAdministrativeObligation(model, at(0) + std::chrono::minutes(30));
    EXPECT_TRUE(readiness.status == AdministrativeStatus::NeedsActionNow);
    EXPECT_TRUE(readiness.latestStart.has_value());
}

TEST(administrativeReadyWhenEverythingIsInPlace)
{
    AdministrativeConsequenceModel model;
    model.deadline = at(100);
    model.actualWorkEffort = core::Duration::fromMinutes(25);
    model.requiredDocuments = {{"d1", "form", DocumentState::Available, std::nullopt}};
    model.approvalChain = {{"a1", "advisor", ApprovalState::Granted, core::Duration::fromMinutes(60), true}};

    const AdministrativeReadiness readiness = evaluateAdministrativeObligation(model, at(0));
    EXPECT_TRUE(readiness.status == AdministrativeStatus::Ready);
    EXPECT_TRUE(readiness.missingDocuments.empty());
    EXPECT_TRUE(readiness.pendingApprovals.empty());
}

TEST(administrativeAtRiskWhileApprovalIsPending)
{
    AdministrativeConsequenceModel model;
    model.deadline = at(100);
    model.approvalChain = {{"a1", "advisor", ApprovalState::Pending, core::Duration::fromMinutes(60), true}};

    const AdministrativeReadiness readiness = evaluateAdministrativeObligation(model, at(0));
    EXPECT_TRUE(readiness.status == AdministrativeStatus::AtRisk);
    EXPECT_EQ(readiness.pendingApprovals.size(), 1u);
}

TEST(administrativeIrreversibilityWeightsAreOrdinalAndUnknownIsNotZero)
{
    double reversible = 0.0;
    double irreversible = 0.0;
    EXPECT_TRUE(irreversibilityWeight(Irreversibility::Reversible, reversible) == core::Availability::Known);
    EXPECT_TRUE(irreversibilityWeight(Irreversibility::Irreversible, irreversible) == core::Availability::Known);
    EXPECT_TRUE(reversible < irreversible);

    double unknown = -1.0;
    EXPECT_TRUE(irreversibilityWeight(Irreversibility::Unknown, unknown) == core::Availability::Unknown);
}

TEST(administrativeModelKeepsChannelsDependenciesAndPenalties)
{
    AdministrativeConsequenceModel model;
    model.deadline = at(10);
    model.alternativeChannels = {"online portal", "mail"};
    model.dependencyIds = {"responsibility-7"};
    model.penalties = {{AdministrativePenaltyKind::Monetary, "late fee", 25.0, "EUR", core::Duration{},
                        false},
                       {AdministrativePenaltyKind::EligibilityLoss, "competition entry closes", std::nullopt,
                        std::nullopt, core::Duration{}, true}};

    EXPECT_EQ(model.alternativeChannels.size(), 2u);
    EXPECT_EQ(model.dependencyIds.size(), 1u);
    EXPECT_EQ(model.penalties.size(), 2u);
    EXPECT_TRUE(model.penalties[1].permanent);
}
