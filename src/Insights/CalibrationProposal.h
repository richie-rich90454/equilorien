#pragma once

#include "Core/Result.h"
#include "Core/Types.h"
#include "Insights/Observations.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::insights {

// A proposal is a suggestion with a lifecycle. It is never applied
// automatically: the user accepts, rejects, modifies or resets it. Only an
// accepted proposal can be materialised as a CalibrationModel, and doing so
// never touches the observations the proposal was derived from.
enum class ProposalState {
    Submitted,
    Accepted,
    Rejected,
    Modified,
    Reset
};

[[nodiscard]] const char* toString(ProposalState state) noexcept;

// Confidence is reported as separate dimensions, never collapsed into a
// single invented percentage.
struct ConfidenceDimensions {
    std::size_t sampleSize{0};
    // Typical dispersion of the calibrated ratio (MAD). Lower is tighter.
    double spread{0.0};
    // Mean recency weight in [0, 1]: how much of the evidence is fresh.
    double recency{0.0};
};

struct CalibrationProposal {
    std::string id;
    // Identifier of the model this would calibrate, e.g. "duration.estimate".
    std::string targetModel;
    double suggestedMultiplier{1.0};
    std::string rationale;
    std::vector<ObservationId> supportingObservationIds;
    ConfidenceDimensions confidence;
    ProposalState state{ProposalState::Submitted};
    // Set only when the user has modified the suggested multiplier.
    std::optional<double> modifiedMultiplier;
    std::optional<core::Instant> decidedAt;

    // The multiplier that would be used if the proposal were accepted now.
    [[nodiscard]] double effectiveMultiplier() const
    {
        if ((state == ProposalState::Modified || state == ProposalState::Accepted) && modifiedMultiplier) {
            return *modifiedMultiplier;
        }
        return suggestedMultiplier;
    }
};

// A separate derived record produced only by accepting a proposal. It is a
// new fact; the historical observations are untouched.
struct CalibrationModel {
    std::string id;
    std::string targetModel;
    double multiplier{1.0};
    std::string sourceProposalId;
    core::Instant acceptedAt{};
};

// Lifecycle transitions. Each returns a new proposal value; the input is not
// changed. Invalid transitions (for example accepting a rejected proposal)
// return a Conflict error.
//
//   Submitted -> Accepted | Rejected | Modified
//   Modified  -> Accepted | Rejected | Modified | Reset
//   Accepted  -> Reset
//   Rejected  -> Reset
//   Reset     -> (terminal; submit a fresh proposal)
[[nodiscard]] core::Result<CalibrationProposal> acceptProposal(const CalibrationProposal& proposal, core::Instant at);
[[nodiscard]] core::Result<CalibrationProposal> rejectProposal(const CalibrationProposal& proposal, core::Instant at);
[[nodiscard]] core::Result<CalibrationProposal> modifyProposal(
    const CalibrationProposal& proposal,
    double multiplier,
    core::Instant at);
[[nodiscard]] core::Result<CalibrationProposal> resetProposal(const CalibrationProposal& proposal, core::Instant at);

// Only valid for an Accepted proposal with a non-empty model id.
[[nodiscard]] core::Result<CalibrationModel> materializeCalibrationModel(
    const CalibrationProposal& proposal,
    std::string modelId,
    core::Instant at);

} // namespace equilorien::insights
