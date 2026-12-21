#pragma once

#include "Application/StateRevision.h"
#include "Core/Result.h"
#include "Scheduling/Repair.h"
#include "Scheduling/Validator.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::application {

class Workspace;

// One request for a revised plan: an external change and how far the plan may
// be disturbed. It is the scheduling repair API applied to the workspace.
struct PlanRevisionRequest {
    scheduling::ScheduleChange change;
    std::optional<core::Instant> freezeUntil;
    double materialityThreshold{1.0};
};

struct PlanRevisionChange {
    enum class Kind {
        Moved,
        Added
    };
    Kind kind{Kind::Moved};
    scheduling::PlanSession session;
};

// What the repair would do. Computing it never writes.
struct PlanRevisionPreview {
    StateRevision baseline;
    bool proposed{false};
    std::string reason;
    std::vector<scheduling::PlanSession> sessions;
    // The plan the preview started from, used to match stored sessions when it
    // is applied.
    std::vector<scheduling::PlanSession> incumbentSessions;
    std::vector<PlanRevisionChange> changes;
    scheduling::DisruptionMeasures disruption;
    double incumbentCost{0.0};
    double repairedCost{0.0};
    // The request the preview was computed for, so a subset can be validated
    // against the same change.
    PlanRevisionRequest request;
};

// Derives the current scheduling input from the workspace, applies the change
// and repairs the plan (PLAN sections 65-67). Read-only.
[[nodiscard]] core::Result<PlanRevisionPreview> previewPlanRevision(Workspace& workspace,
                                                                    const PlanRevisionRequest& request);

// Applies a preview after re-checking its baseline revision. A preview computed
// from an outdated state is a StaleResult and nothing is written. Sessions that
// the repair dropped are marked superseded, not deleted.
[[nodiscard]] core::Status applyPlanRevision(Workspace& workspace, const PlanRevisionPreview& preview);

// One proposed change with the text a selection list needs.
struct PlanRevisionChangeSummary {
    std::size_t index{0};
    bool moved{true};
    std::string activityId;
    core::Instant begin{};
    core::Instant end{};
    core::Duration effort{};
};

[[nodiscard]] std::vector<PlanRevisionChangeSummary> summarizePlanRevision(const PlanRevisionPreview& preview);

// Applies only the selected changes (indices into preview.changes). The
// resulting plan is validated independently first; an incompatible subset
// writes nothing and reports why through `report`. Unselected changes leave
// their sessions untouched.
[[nodiscard]] core::Status applyPlanRevisionSubset(Workspace& workspace, const PlanRevisionPreview& preview,
                                                   const std::vector<std::size_t>& selectedChanges,
                                                   scheduling::ValidationReport* report = nullptr);

} // namespace equilorien::application
