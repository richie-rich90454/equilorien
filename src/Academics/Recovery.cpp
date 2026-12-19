#include "Academics/Recovery.h"

#include <algorithm>
#include <numeric>
#include <utility>

namespace equilorien::academics {
namespace {

core::Error recoveryError(core::ErrorCode code, std::string message)
{
    return core::makeError(code, std::move(message), "recovery");
}

struct AttemptView {
    std::size_t index{0};
    double percent{0.0};
    core::Instant recordedAt{};
    bool approved{true};
    bool correction{false};
    bool alternative{false};
    bool resubmission{false};
};

double percentOf(const RecoveryAttempt& attempt)
{
    return attempt.score / attempt.maxScore * 100.0;
}

std::size_t maxIndex(const std::vector<AttemptView>& views)
{
    return std::max_element(views.begin(), views.end(),
                            [](const AttemptView& a, const AttemptView& b) { return a.percent < b.percent; })
        ->index;
}

} // namespace

core::Result<RecoveryOutcome> evaluateRecovery(const RecoveryPolicy& policy,
                                               const std::vector<RecoveryAttempt>& attempts,
                                               std::optional<core::Instant> now)
{
    if (policy.kind == RecoveryKind::Unknown) {
        return recoveryError(core::ErrorCode::Unsupported, "recovery policy kind is unknown and cannot be evaluated");
    }
    if (policy.kind == RecoveryKind::Capped && !policy.capPercent.has_value()) {
        return recoveryError(core::ErrorCode::InvalidArgument, "capped recovery requires a cap percentage");
    }

    RecoveryOutcome outcome;
    if (policy.maxAttempts.has_value()) {
        outcome.attemptsRemaining = std::max(0, *policy.maxAttempts - static_cast<int>(attempts.size()));
    }
    if (policy.windowStart.has_value() && policy.windowEnd.has_value() && now.has_value()) {
        outcome.outsideWindow = *now < *policy.windowStart || *now > *policy.windowEnd;
    }

    std::vector<AttemptView> ordered;
    ordered.reserve(attempts.size());
    for (std::size_t i = 0; i < attempts.size(); ++i) {
        const RecoveryAttempt& attempt = attempts[i];
        if (attempt.maxScore <= 0.0 || !(attempt.score >= 0.0)) {
            return recoveryError(core::ErrorCode::InvalidArgument, "attempt has a non-positive maximum score");
        }
        ordered.push_back(AttemptView{i, percentOf(attempt), attempt.recordedAt, attempt.approved,
                                      attempt.correction, attempt.alternativeAssignment, attempt.resubmission});
    }
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const AttemptView& a, const AttemptView& b) { return a.recordedAt < b.recordedAt; });

    if (ordered.empty()) {
        outcome.note = "no attempts recorded";
        return outcome;
    }

    const AttemptView original = ordered.front();
    std::vector<AttemptView> retakes;
    for (std::size_t i = 1; i < ordered.size(); ++i) {
        const AttemptView& view = ordered[i];
        if (policy.windowStart.has_value() && view.recordedAt < *policy.windowStart) {
            continue;
        }
        if (policy.windowEnd.has_value() && view.recordedAt > *policy.windowEnd) {
            continue;
        }
        retakes.push_back(view);
    }

    bool anyApprovedRetake = false;
    bool anyUnapprovedRetake = false;
    std::vector<AttemptView> acceptedRetakes;
    for (const AttemptView& view : retakes) {
        if (policy.requiresApproval && !view.approved) {
            anyUnapprovedRetake = true;
            continue;
        }
        anyApprovedRetake = true;
        acceptedRetakes.push_back(view);
    }
    outcome.awaitingApproval = policy.requiresApproval && anyUnapprovedRetake && !anyApprovedRetake;

    std::vector<AttemptView> accepted;
    accepted.push_back(original);
    accepted.insert(accepted.end(), acceptedRetakes.begin(), acceptedRetakes.end());

    auto finish = [&outcome, &policy](double percent, std::vector<std::size_t> counted) {
        if (policy.capPercent.has_value() && policy.kind == RecoveryKind::Capped && percent > *policy.capPercent) {
            percent = *policy.capPercent;
            outcome.capApplied = true;
        }
        outcome.effectivePercent = percent;
        outcome.countedAttempts = std::move(counted);
        return outcome;
    };

    if (!policy.eligible && policy.kind != RecoveryKind::None) {
        outcome.note = "not eligible for recovery; original score stands";
        return finish(original.percent, {original.index});
    }

    switch (policy.kind) {
    case RecoveryKind::None:
    case RecoveryKind::Extension:
        outcome.note = policy.kind == RecoveryKind::Extension ? "deadline extension only; score unchanged"
                                                             : "no recovery";
        return finish(original.percent, {original.index});

    case RecoveryKind::FullRetake:
    case RecoveryKind::Replacement:
    case RecoveryKind::MostRecent:
        return finish(accepted.back().percent, {accepted.back().index});

    case RecoveryKind::HighestRetained:
    case RecoveryKind::Unlimited: {
        const std::size_t best = maxIndex(accepted);
        return finish(attempts[best].score / attempts[best].maxScore * 100.0, {best});
    }

    case RecoveryKind::LimitedAttempts: {
        const int limit = std::max(0, policy.maxAttempts.value_or(static_cast<int>(ordered.size())));
        std::vector<AttemptView> limited(ordered.begin(),
                                         ordered.begin() + std::min<std::size_t>(ordered.size(),
                                                                                static_cast<std::size_t>(limit)));
        if (limited.empty()) {
            return finish(original.percent, {original.index});
        }
        const std::size_t best = maxIndex(limited);
        return finish(attempts[best].score / attempts[best].maxScore * 100.0, {best});
    }

    case RecoveryKind::Average: {
        std::vector<std::size_t> counted;
        double sum = 0.0;
        for (const AttemptView& view : accepted) {
            counted.push_back(view.index);
            sum += view.percent;
        }
        return finish(sum / static_cast<double>(accepted.size()), std::move(counted));
    }

    case RecoveryKind::Capped: {
        const std::size_t best = maxIndex(accepted);
        return finish(attempts[best].score / attempts[best].maxScore * 100.0, {best});
    }

    case RecoveryKind::Partial: {
        if (acceptedRetakes.empty()) {
            return finish(original.percent, {original.index});
        }
        const std::size_t best = maxIndex(acceptedRetakes);
        const double bestPercent = attempts[best].score / attempts[best].maxScore * 100.0;
        const double effective = original.percent + policy.partialWeight * (bestPercent - original.percent);
        return finish(std::max(original.percent, effective), {original.index, best});
    }

    case RecoveryKind::Correction: {
        for (auto it = accepted.rbegin(); it != accepted.rend(); ++it) {
            if (it->correction) {
                return finish(it->percent, {it->index});
            }
        }
        return finish(original.percent, {original.index});
    }

    case RecoveryKind::Conditional: {
        const AttemptView& latest = accepted.back();
        if (latest.index != original.index && latest.percent > original.percent) {
            return finish(latest.percent, {latest.index});
        }
        return finish(original.percent, {original.index});
    }

    case RecoveryKind::TeacherApproval: {
        if (outcome.awaitingApproval) {
            outcome.note = "retake awaiting teacher approval; original score stands";
            return finish(original.percent, {original.index});
        }
        return finish(accepted.back().percent, {accepted.back().index});
    }

    case RecoveryKind::AlternativeAssignment: {
        std::vector<AttemptView> alternatives;
        for (const AttemptView& view : acceptedRetakes) {
            if (view.alternative) {
                alternatives.push_back(view);
            }
        }
        if (alternatives.empty()) {
            return finish(original.percent, {original.index});
        }
        const std::size_t best = maxIndex(alternatives);
        const double bestPercent = attempts[best].score / attempts[best].maxScore * 100.0;
        return finish(std::max(original.percent, bestPercent), {best});
    }

    case RecoveryKind::Resubmission: {
        for (auto it = accepted.rbegin(); it != accepted.rend(); ++it) {
            if (it->resubmission) {
                return finish(it->percent, {it->index});
            }
        }
        return finish(accepted.back().percent, {accepted.back().index});
    }

    case RecoveryKind::Unknown:
        break;
    }
    return recoveryError(core::ErrorCode::Unsupported, "recovery policy kind is unknown");
}

const char* toString(RecoveryKind kind) noexcept
{
    switch (kind) {
    case RecoveryKind::None: return "none";
    case RecoveryKind::FullRetake: return "full retake";
    case RecoveryKind::Partial: return "partial";
    case RecoveryKind::HighestRetained: return "highest retained";
    case RecoveryKind::MostRecent: return "most recent";
    case RecoveryKind::Average: return "average";
    case RecoveryKind::Replacement: return "replacement";
    case RecoveryKind::Capped: return "capped";
    case RecoveryKind::Correction: return "correction";
    case RecoveryKind::Conditional: return "conditional";
    case RecoveryKind::TeacherApproval: return "teacher approval";
    case RecoveryKind::LimitedAttempts: return "limited attempts";
    case RecoveryKind::Unlimited: return "unlimited";
    case RecoveryKind::AlternativeAssignment: return "alternative assignment";
    case RecoveryKind::Extension: return "extension";
    case RecoveryKind::Resubmission: return "resubmission";
    case RecoveryKind::Unknown: return "unknown";
    }
    return "unknown";
}

} // namespace equilorien::academics
