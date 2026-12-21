#include "Decisions/AdministrativeConsequences.h"

#include <algorithm>
#include <string>

namespace equilorien::decisions {
namespace {

bool documentReady(const RequiredDocument& document)
{
    return document.state == DocumentState::Available || document.state == DocumentState::Submitted
        || document.state == DocumentState::Waived;
}

std::string minutesText(core::Duration duration)
{
    return std::to_string(duration.minutes()) + " min";
}

} // namespace

const char* toString(Irreversibility value) noexcept
{
    switch (value) {
    case Irreversibility::Reversible: return "reversible";
    case Irreversibility::ReversibleWithCost: return "reversible-with-cost";
    case Irreversibility::PartiallyReversible: return "partially-reversible";
    case Irreversibility::Irreversible: return "irreversible";
    case Irreversibility::Unknown: return "unknown";
    }
    return "unknown";
}

const char* toString(AdministrativeStatus value) noexcept
{
    switch (value) {
    case AdministrativeStatus::Ready: return "ready";
    case AdministrativeStatus::NeedsActionNow: return "needs-action-now";
    case AdministrativeStatus::AtRisk: return "at-risk";
    case AdministrativeStatus::Impossible: return "impossible";
    case AdministrativeStatus::Unknown: return "unknown";
    }
    return "unknown";
}

const char* toString(AdministrativePenaltyKind value) noexcept
{
    switch (value) {
    case AdministrativePenaltyKind::Monetary: return "monetary";
    case AdministrativePenaltyKind::EligibilityLoss: return "eligibility-loss";
    case AdministrativePenaltyKind::DelayedDependents: return "delayed-dependents";
    case AdministrativePenaltyKind::LostOpportunity: return "lost-opportunity";
    case AdministrativePenaltyKind::Reputation: return "reputation";
    case AdministrativePenaltyKind::Other: return "other";
    }
    return "other";
}

core::Availability irreversibilityWeight(Irreversibility irreversibility, double& weight)
{
    weight = 0.0;
    switch (irreversibility) {
    case Irreversibility::Reversible:
        weight = 1.0;
        return core::Availability::Known;
    case Irreversibility::ReversibleWithCost:
        weight = 2.0;
        return core::Availability::Known;
    case Irreversibility::PartiallyReversible:
        weight = 3.0;
        return core::Availability::Known;
    case Irreversibility::Irreversible:
        weight = 4.0;
        return core::Availability::Known;
    case Irreversibility::Unknown: return core::Availability::Unknown;
    }
    return core::Availability::Unknown;
}

core::Duration requiredLeadTime(const AdministrativeConsequenceModel& model, core::Instant now)
{
    core::Duration documentDelay;
    for (const RequiredDocument& document : model.requiredDocuments) {
        if (documentReady(document) || !document.availableAt) {
            continue;
        }
        if (*document.availableAt > now) {
            documentDelay = std::max(documentDelay, core::Duration::fromSeconds((*document.availableAt - now).count()));
        }
    }

    core::Duration approvalTime;
    for (const ApprovalStep& step : model.approvalChain) {
        if (!step.required || step.state == ApprovalState::Granted || step.state == ApprovalState::NotRequired) {
            continue;
        }
        if (step.state == ApprovalState::Pending) {
            approvalTime += step.expectedProcessingTime;
        }
    }
    return documentDelay + approvalTime + model.actualWorkEffort;
}

AdministrativeReadiness evaluateAdministrativeObligation(const AdministrativeConsequenceModel& model,
                                                         core::Instant now)
{
    AdministrativeReadiness readiness;
    readiness.knownLeadTime = requiredLeadTime(model, now);

    bool unknowable = false;
    for (const RequiredDocument& document : model.requiredDocuments) {
        if (documentReady(document)) {
            continue;
        }
        if (document.state == DocumentState::Missing || document.state == DocumentState::Required
            || document.state == DocumentState::Unknown) {
            readiness.missingDocuments.push_back(document.name.empty() ? document.id : document.name);
        }
        if (!document.availableAt) {
            unknowable = true;
        }
    }
    for (const ApprovalStep& step : model.approvalChain) {
        if (!step.required || step.state == ApprovalState::Granted || step.state == ApprovalState::NotRequired) {
            continue;
        }
        readiness.pendingApprovals.push_back(step.approver.empty() ? step.id : step.approver);
        if (step.state == ApprovalState::Unknown || step.state == ApprovalState::Rejected) {
            unknowable = true;
        }
    }

    if (unknowable) {
        readiness.status = AdministrativeStatus::Unknown;
        readiness.availability = core::Availability::Unknown;
        readiness.explanation = "a required document, approval or date is unknown; the known lead time is "
            + minutesText(readiness.knownLeadTime) + " but the verdict is not claimed";
        return readiness;
    }

    const core::Instant earliest = now + readiness.knownLeadTime.value();
    readiness.earliestSubmission = earliest;
    readiness.latestStart = model.deadline - readiness.knownLeadTime.value();
    readiness.availability = core::Availability::Known;

    const core::Instant outcomeReady = earliest + model.externalProcessingTime.value();
    if (earliest > model.deadline) {
        readiness.status = AdministrativeStatus::Impossible;
        readiness.explanation = "the known lead time of " + minutesText(readiness.knownLeadTime)
            + " cannot finish before the deadline";
    } else if (readiness.latestStart <= now) {
        readiness.status = AdministrativeStatus::NeedsActionNow;
        readiness.explanation = "the deadline is met only if the remaining work starts now";
    } else if (!readiness.missingDocuments.empty() || !readiness.pendingApprovals.empty()) {
        readiness.status = AdministrativeStatus::AtRisk;
        readiness.explanation = "feasible, but documents or approvals are still pending";
    } else {
        readiness.status = AdministrativeStatus::Ready;
        readiness.explanation = "everything required is in place";
    }
    if (outcomeReady > model.deadline && readiness.status != AdministrativeStatus::Impossible) {
        readiness.explanation += "; external processing of " + minutesText(model.externalProcessingTime)
            + " finishes after the deadline even with an on-time submission";
    }
    return readiness;
}

} // namespace equilorien::decisions
