#include "Insights/CalibrationProposal.h"

#include <cmath>
#include <utility>

namespace equilorien::insights {

const char* toString(ProposalState state) noexcept
{
    switch (state) {
    case ProposalState::Submitted: return "submitted";
    case ProposalState::Accepted: return "accepted";
    case ProposalState::Rejected: return "rejected";
    case ProposalState::Modified: return "modified";
    case ProposalState::Reset: return "reset";
    }
    return "unknown";
}

namespace {

core::Error invalidTransition(ProposalState from, const char* action)
{
    return core::makeError(
        core::ErrorCode::Conflict,
        std::string("cannot ") + action + " a proposal in state '" + toString(from) + "'",
        "calibration proposal");
}

core::Result<CalibrationProposal> transition(
    const CalibrationProposal& proposal,
    ProposalState next,
    core::Instant at)
{
    CalibrationProposal result = proposal;
    result.state = next;
    result.decidedAt = at;
    return result;
}

} // namespace

core::Result<CalibrationProposal> acceptProposal(const CalibrationProposal& proposal, core::Instant at)
{
    if (proposal.state != ProposalState::Submitted && proposal.state != ProposalState::Modified) {
        return invalidTransition(proposal.state, "accept");
    }
    if (!(proposal.effectiveMultiplier() > 0.0) || !std::isfinite(proposal.effectiveMultiplier())) {
        return core::makeError(
            core::ErrorCode::Validation,
            "accepted multiplier must be finite and positive",
            "calibration proposal");
    }
    return transition(proposal, ProposalState::Accepted, at);
}

core::Result<CalibrationProposal> rejectProposal(const CalibrationProposal& proposal, core::Instant at)
{
    if (proposal.state != ProposalState::Submitted && proposal.state != ProposalState::Modified) {
        return invalidTransition(proposal.state, "reject");
    }
    return transition(proposal, ProposalState::Rejected, at);
}

core::Result<CalibrationProposal> modifyProposal(
    const CalibrationProposal& proposal,
    double multiplier,
    core::Instant at)
{
    if (proposal.state != ProposalState::Submitted && proposal.state != ProposalState::Modified) {
        return invalidTransition(proposal.state, "modify");
    }
    if (!(multiplier > 0.0) || !std::isfinite(multiplier)) {
        return core::makeError(
            core::ErrorCode::Validation,
            "modified multiplier must be finite and positive",
            "calibration proposal");
    }
    CalibrationProposal result = proposal;
    result.state = ProposalState::Modified;
    result.modifiedMultiplier = multiplier;
    result.decidedAt = at;
    return result;
}

core::Result<CalibrationProposal> resetProposal(const CalibrationProposal& proposal, core::Instant at)
{
    if (proposal.state != ProposalState::Accepted && proposal.state != ProposalState::Rejected
        && proposal.state != ProposalState::Modified) {
        return invalidTransition(proposal.state, "reset");
    }
    return transition(proposal, ProposalState::Reset, at);
}

core::Result<CalibrationModel> materializeCalibrationModel(
    const CalibrationProposal& proposal,
    std::string modelId,
    core::Instant at)
{
    if (proposal.state != ProposalState::Accepted) {
        return core::makeError(
            core::ErrorCode::Conflict,
            "only an accepted proposal can produce a calibration model",
            "calibration proposal");
    }
    if (modelId.empty()) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "calibration model id must not be empty",
            "calibration proposal");
    }
    CalibrationModel model;
    model.id = std::move(modelId);
    model.targetModel = proposal.targetModel;
    model.multiplier = proposal.effectiveMultiplier();
    model.sourceProposalId = proposal.id;
    model.acceptedAt = at;
    return model;
}

} // namespace equilorien::insights
