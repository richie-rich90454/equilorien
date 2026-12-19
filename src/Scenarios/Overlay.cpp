#include "Scenarios/Overlay.h"

#include <string>

namespace equilorien::scenarios {

OverlayResult applyOverlay(const BaselineSnapshot& baseline, const Scenario& scenario)
{
    OverlayResult result;
    result.derived = baseline;

    const bool revisionMismatch = baseline.revision() != scenario.baselineRevision();

    for (const ScenarioChange& change : scenario.changes()) {
        const Value current =
            baseline.find(change.entity, change.field).value_or(Value::absent());

        if (revisionMismatch) {
            result.conflicts.push_back(OverlayConflict{
                ConflictKind::RevisionMismatch,
                change,
                scenario.baselineRevision(),
                baseline.revision(),
                current});
            continue;
        }

        if (!(current == change.oldValue)) {
            result.conflicts.push_back(OverlayConflict{
                ConflictKind::ValueMismatch,
                change,
                scenario.baselineRevision(),
                baseline.revision(),
                current});
            continue;
        }

        if (change.newValue.isAbsent()) {
            result.derived.erase(change.entity, change.field);
        } else {
            result.derived.set(change.entity, change.field, change.newValue);
        }
    }

    return result;
}

core::Result<ValidatedChangeSet> prepareApply(
    const BaselineSnapshot& baseline,
    const Scenario& scenario)
{
    const OverlayResult overlay = applyOverlay(baseline, scenario);
    if (overlay.hasConflicts()) {
        return core::makeError(
            core::ErrorCode::Conflict,
            "scenario conflicts with the current baseline",
            scenario.name() + ": " + std::to_string(overlay.conflicts.size())
                + " conflicting change(s)");
    }

    ValidatedChangeSet changeSet;
    changeSet.baselineRevision = baseline.revision();
    changeSet.changes = scenario.changes();
    return changeSet;
}

} // namespace equilorien::scenarios
