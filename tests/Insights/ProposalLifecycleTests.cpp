#include "Insights/CalibrationProposal.h"
#include "Insights/DurationCalibration.h"

#include "TestHarness.h"

#include <chrono>
#include <string>
#include <vector>

using equilorien::core::Duration;
using equilorien::core::ErrorCode;
using equilorien::core::Instant;
using equilorien::insights::CalibrationProposal;
using equilorien::insights::CalibrationScope;
using equilorien::insights::DurationCalibrationConfig;
using equilorien::insights::DurationObservation;
using equilorien::insights::ObservationId;
using equilorien::insights::ProposalState;
using equilorien::insights::acceptProposal;
using equilorien::insights::calibrateDuration;
using equilorien::insights::materializeCalibrationModel;
using equilorien::insights::modifyProposal;
using equilorien::insights::rejectProposal;
using equilorien::insights::resetProposal;

namespace {

Instant fixedInstant()
{
    return Instant(std::chrono::seconds(1'700'000'000));
}

CalibrationProposal submittedProposal()
{
    CalibrationProposal proposal;
    proposal.id = "proposal-1";
    proposal.targetModel = "duration.estimate";
    proposal.suggestedMultiplier = 1.4;
    proposal.rationale = "test proposal";
    return proposal;
}

} // namespace

TEST(proposalLifecycleAcceptRejectModifyReset)
{
    const Instant at = fixedInstant();
    const CalibrationProposal submitted = submittedProposal();

    const auto accepted = acceptProposal(submitted, at);
    EXPECT_TRUE(accepted.hasValue());
    EXPECT_EQ(accepted.value().state, ProposalState::Accepted);
    EXPECT_TRUE(accepted.value().decidedAt.has_value());

    // Accepted proposals cannot be accepted or modified again.
    const auto doubleAccept = acceptProposal(accepted.value(), at);
    EXPECT_FALSE(doubleAccept.hasValue());
    EXPECT_EQ(doubleAccept.error().code, ErrorCode::Conflict);

    const auto rejected = rejectProposal(submitted, at);
    EXPECT_TRUE(rejected.hasValue());
    EXPECT_EQ(rejected.value().state, ProposalState::Rejected);

    const auto modified = modifyProposal(submitted, 1.75, at);
    EXPECT_TRUE(modified.hasValue());
    EXPECT_EQ(modified.value().state, ProposalState::Modified);
    EXPECT_NEAR(modified.value().effectiveMultiplier(), 1.75, 1e-12);

    const auto modifiedThenAccepted = acceptProposal(modified.value(), at);
    EXPECT_TRUE(modifiedThenAccepted.hasValue());
    EXPECT_EQ(modifiedThenAccepted.value().state, ProposalState::Accepted);
    EXPECT_NEAR(modifiedThenAccepted.value().effectiveMultiplier(), 1.75, 1e-12);

    const auto reset = resetProposal(accepted.value(), at);
    EXPECT_TRUE(reset.hasValue());
    EXPECT_EQ(reset.value().state, ProposalState::Reset);

    // Reset is terminal: a fresh proposal must be submitted.
    const auto acceptAfterReset = acceptProposal(reset.value(), at);
    EXPECT_FALSE(acceptAfterReset.hasValue());
    EXPECT_EQ(acceptAfterReset.error().code, ErrorCode::Conflict);

    // Invalid multipliers are rejected, not silently clamped.
    const auto invalidModify = modifyProposal(submitted, 0.0, at);
    EXPECT_FALSE(invalidModify.hasValue());
    EXPECT_EQ(invalidModify.error().code, ErrorCode::Validation);
}

TEST(acceptedProposalProducesSeparateModelAndNeverRewritesObservations)
{
    std::vector<DurationObservation> observations;
    for (int i = 0; i < 5; ++i) {
        DurationObservation record;
        record.id = ObservationId("obs-" + std::to_string(i));
        record.responsibilityTypeId = "study";
        record.domainId = "academics";
        record.estimated = Duration::fromMinutes(60.0);
        record.actual = Duration::fromMinutes(90.0);
        record.completedAt = Instant(std::chrono::seconds(static_cast<std::int64_t>(i) * 86400));
        observations.push_back(record);
    }
    const std::vector<DurationObservation> before = observations;

    DurationCalibrationConfig config;
    config.proposalIdFactory = [] { return std::string("proposal-immutability"); };
    CalibrationScope scope;
    scope.responsibilityTypeId = "study";

    const auto outcome = calibrateDuration(observations, scope, config);
    EXPECT_TRUE(outcome.hasProposal());

    const Instant at = fixedInstant();
    const auto accepted = acceptProposal(*outcome.proposal, at);
    EXPECT_TRUE(accepted.hasValue());

    const auto model = materializeCalibrationModel(accepted.value(), "model-1", at);
    EXPECT_TRUE(model.hasValue());
    EXPECT_EQ(model.value().sourceProposalId, std::string("proposal-immutability"));
    EXPECT_NEAR(model.value().multiplier, 1.5, 1e-9);

    EXPECT_EQ(observations.size(), before.size());
    for (std::size_t i = 0; i < observations.size(); ++i) {
        EXPECT_EQ(observations[i].id, before[i].id);
        EXPECT_EQ(observations[i].estimated, before[i].estimated);
        EXPECT_EQ(observations[i].actual, before[i].actual);
        EXPECT_EQ(observations[i].completedAt, before[i].completedAt);
    }

    // A model can only be materialised from an accepted proposal.
    const auto fromSubmitted = materializeCalibrationModel(submittedProposal(), "model-2", at);
    EXPECT_FALSE(fromSubmitted.hasValue());
    EXPECT_EQ(fromSubmitted.error().code, ErrorCode::Conflict);
}
