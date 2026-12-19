#pragma once

#include "Core/Types.h"

#include <string>

namespace equilorien::insights {

// Observations are immutable historical facts. Nothing in this module ever
// rewrites them; calibrations and proposals are derived records kept beside
// the history they were derived from.
using ObservationId = core::StrongId<struct ObservationTag>;

// How long a piece of work actually took compared with the estimate that was
// made before doing it.
struct DurationObservation {
    ObservationId id;
    std::string responsibilityTypeId;
    std::string domainId;
    core::Duration estimated;
    core::Duration actual;
    core::Instant completedAt{};
};

// The outcome of one assessment and the preparation that preceded it.
struct PreparationObservation {
    ObservationId id;
    std::string assessmentId;
    core::Duration minutesPrepared;
    core::Score resultingScore;
    core::Score maxScore;
    // Difficulty classification as stated by the assessment, not inferred.
    core::Ordinal difficulty{core::Ordinal::Medium};
    std::string preparationMethod;
    core::Instant observedAt{};
};

// A score that was projected before an outcome was recorded, paired with the
// score that was actually recorded afterwards.
struct ProjectionObservation {
    ObservationId id;
    std::string responsibilityTypeId;
    std::string domainId;
    double projectedScore{0.0};
    double recordedScore{0.0};
    core::Instant observedAt{};
};

// A session that ran past its planned length.
struct SessionOverrunObservation {
    ObservationId id;
    std::string responsibilityTypeId;
    std::string domainId;
    core::Duration planned;
    core::Duration actual;
    core::Instant completedAt{};

    [[nodiscard]] bool isOverrun() const { return actual > planned; }
    [[nodiscard]] core::Duration overrun() const
    {
        return actual > planned ? actual - planned : core::Duration::zero();
    }
};

} // namespace equilorien::insights
