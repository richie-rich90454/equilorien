#include "Decisions/Slack.h"

#include <algorithm>
#include <string>
#include <vector>

namespace equilorien::decisions {
namespace {

std::vector<core::Interval> subtractAll(
    core::Interval interval,
    const std::vector<core::Interval>& blocked)
{
    std::vector<core::Interval> pieces{interval};
    for (const core::Interval& block : blocked) {
        std::vector<core::Interval> next;
        for (const core::Interval& piece : pieces) {
            const std::vector<core::Interval> remainder = piece.subtract(block);
            next.insert(next.end(), remainder.begin(), remainder.end());
        }
        pieces = std::move(next);
    }
    return pieces;
}

} // namespace

SlackResult computeSlack(const SlackInput& input)
{
    SlackResult result;
    result.remainingEffort = input.remainingEffort.hasValue()
        ? input.remainingEffort.value()
        : core::Duration::zero();

    if (!input.remainingEffort.hasValue()
        || input.remainingEffort.availability() == core::Availability::Unknown
        || input.remainingEffort.availability() == core::Availability::NotApplicable) {
        result.availability = core::Availability::Unknown;
        result.slack = core::Duration::zero();
        result.feasible = false;
        result.hasNegativeSlack = false;
        result.basis = "remaining effort is unknown; the zero balance is not an estimate of slack";
        return result;
    }

    std::vector<core::Interval> blocked;
    blocked.reserve(input.commitments.size() + input.protectedTime.size() + input.dependencyWindows.size());
    blocked.insert(blocked.end(), input.commitments.begin(), input.commitments.end());
    blocked.insert(blocked.end(), input.protectedTime.begin(), input.protectedTime.end());
    blocked.insert(blocked.end(), input.dependencyWindows.begin(), input.dependencyWindows.end());

    core::Duration capacity;
    for (const core::Interval& window : input.availableWindows) {
        if (window.isEmpty() || window.isUnbounded()) {
            continue;
        }
        core::Instant begin = window.begin();
        core::Instant end = window.end();
        if (input.earliestStart) {
            begin = std::max(begin, *input.earliestStart);
        }
        if (input.deadline) {
            end = std::min(end, *input.deadline);
        }
        if (begin >= end) {
            continue;
        }
        for (const core::Interval& piece : subtractAll(core::Interval(begin, end), blocked)) {
            if (piece.isEmpty()) {
                continue;
            }
            const core::Duration duration = piece.duration();
            if (duration < input.minimumSessionLength) {
                continue;
            }
            result.usableWindows.push_back(piece);
            capacity += duration;
        }
    }

    result.availability = input.remainingEffort.availability();
    result.feasibleCapacity = capacity;
    result.slack = capacity - result.remainingEffort;
    result.feasible = !result.slack.isNegative();
    result.hasNegativeSlack = result.slack.isNegative();
    result.basis = "feasibleCapacity(" + std::to_string(capacity.minutes()) + " min) - remainingEffort("
        + std::to_string(result.remainingEffort.minutes()) + " min) over "
        + std::to_string(result.usableWindows.size()) + " usable window(s)";
    return result;
}

} // namespace equilorien::decisions
