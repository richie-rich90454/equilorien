#pragma once

#include "Core/Result.h"
#include "Scenarios/Scenario.h"

#include <vector>

namespace equilorien::scenarios {

enum class ConflictKind {
    // The baseline is no longer at the revision the scenario was recorded against.
    RevisionMismatch,
    // The baseline value is not the value the scenario recorded as its old value.
    ValueMismatch
};

struct OverlayConflict {
    ConflictKind kind{ConflictKind::RevisionMismatch};
    ScenarioChange change;
    Revision scenarioRevision{0};
    Revision baselineRevision{0};
    Value baselineValue;
};

struct OverlayResult {
    BaselineSnapshot derived;
    std::vector<OverlayConflict> conflicts;

    [[nodiscard]] bool hasConflicts() const noexcept { return !conflicts.empty(); }
};

// Applies the scenario's changes on top of a copy of the baseline. Conflicting
// changes are reported and skipped; the baseline itself is never modified.
[[nodiscard]] OverlayResult applyOverlay(const BaselineSnapshot& baseline, const Scenario& scenario);

// The validated change set a caller may commit. The scenario never commits it.
struct ValidatedChangeSet {
    Revision baselineRevision{0};
    std::vector<ScenarioChange> changes;
};

// Returns the change set only when the overlay applies cleanly; otherwise a
// Conflict error describes why it must not be committed.
[[nodiscard]] core::Result<ValidatedChangeSet> prepareApply(
    const BaselineSnapshot& baseline,
    const Scenario& scenario);

} // namespace equilorien::scenarios
