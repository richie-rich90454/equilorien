#include "Allocation/Allocator.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <vector>

namespace equilorien::allocation {
namespace {

constexpr double kNegInf = -std::numeric_limits<double>::max();

bool grouped(const AllocationCandidate& candidate) { return !candidate.groupId.empty(); }

AllocationResult infeasible(const AllocationProblem& problem, const std::string& detail)
{
    AllocationResult result;
    result.status = core::SolverStatus::Infeasible;
    result.statusDetail = detail;
    for (const auto& candidate : problem.candidates) {
        result.entries.push_back(AllocationEntry{candidate.id, candidate.effectiveMinimum(), 0.0});
        result.unallocated.push_back(candidate.id);
    }
    return result;
}

// Counts every group benefit exactly once and fills the reporting entries.
AllocationResult report(const AllocationProblem& problem, const std::map<std::string, core::Duration>& allocation,
                        const BenefitFunction& benefit, const GroupBenefitFunction& groupBenefit,
                        core::SolverStatus status, std::string detail)
{
    AllocationResult result;
    result.status = status;
    result.statusDetail = std::move(detail);

    std::map<std::string, std::vector<std::string>> members;
    std::map<std::string, core::Duration> totals;
    std::map<std::string, std::size_t> entryIndex;
    for (const auto& candidate : problem.candidates) {
        const core::Duration effort = allocation.at(candidate.id);
        entryIndex[candidate.id] = result.entries.size();
        result.entries.push_back(AllocationEntry{candidate.id, effort, 0.0});
        if (effort.isZero()) {
            result.unallocated.push_back(candidate.id);
        }
        if (grouped(candidate)) {
            members[candidate.groupId].push_back(candidate.id);
            totals[candidate.groupId] += effort;
        } else {
            result.entries.back().benefit = benefit ? benefit(candidate, effort) : 0.0;
            result.objectiveValue += result.entries.back().benefit;
        }
    }

    for (const auto& [groupId, ids] : members) {
        const core::Duration total = totals[groupId];
        const double value = groupBenefit ? groupBenefit(groupId, total) : 0.0;
        result.groups.push_back(AllocationGroupEntry{groupId, total, value, ids});
        result.objectiveValue += value;

        // Reporting only: each member shows a share of the group benefit
        // proportional to its effort. The value is counted once, in groups.
        if (total.seconds() > 0) {
            for (const std::string& id : ids) {
                const core::Duration effort = allocation.at(id);
                const double share =
                    value * (static_cast<double>(effort.seconds()) / static_cast<double>(total.seconds()));
                result.entries[entryIndex[id]].benefit = share;
            }
        }
    }
    return result;
}

std::map<std::string, core::Duration> groupTotals(const AllocationProblem& problem,
                                                  const std::map<std::string, core::Duration>& allocation)
{
    std::map<std::string, core::Duration> totals;
    for (const auto& candidate : problem.candidates) {
        if (grouped(candidate)) {
            totals[candidate.groupId] += allocation.at(candidate.id);
        }
    }
    return totals;
}

std::set<std::int64_t> achievableUnits(const std::vector<const AllocationCandidate*>& members, std::int64_t unit)
{
    std::set<std::int64_t> reachable{0};
    for (const AllocationCandidate* member : members) {
        std::set<std::int64_t> next;
        for (const std::int64_t base : reachable) {
            for (core::Duration effort = member->effectiveMinimum(); effort <= member->maximum;
                 effort += member->increment) {
                next.insert(base + effort.seconds() / unit);
            }
        }
        reachable = std::move(next);
    }
    return reachable;
}

// Deterministic distribution of a chosen group total: lexicographically
// smallest effort vector that keeps every member within its bounds. Feasibility
// of the remainder is checked against the suffix reachable sets, so a greedy
// choice never strands the remaining members.
std::optional<std::vector<core::Duration>> distributeGroupTotal(const std::vector<const AllocationCandidate*>& members,
                                                                core::Duration target, std::int64_t unit)
{
    const std::size_t count = members.size();
    std::vector<std::set<std::int64_t>> suffix(count + 1);
    suffix[count].insert(0);
    for (std::size_t index = count; index-- > 0;) {
        const AllocationCandidate& member = *members[index];
        for (const std::int64_t rest : suffix[index + 1]) {
            for (core::Duration effort = member.effectiveMinimum(); effort <= member.maximum;
                 effort += member.increment) {
                suffix[index].insert(effort.seconds() / unit + rest);
            }
        }
    }

    const std::int64_t targetUnits = target.seconds() / unit;
    if (suffix[0].count(targetUnits) == 0) {
        return std::nullopt;
    }

    std::vector<core::Duration> result;
    result.reserve(count);
    std::int64_t remaining = targetUnits;
    for (std::size_t index = 0; index < count; ++index) {
        const AllocationCandidate& member = *members[index];
        bool chosen = false;
        for (core::Duration effort = member.effectiveMinimum(); effort <= member.maximum; effort += member.increment) {
            const std::int64_t effortUnits = effort.seconds() / unit;
            if (effortUnits <= remaining && suffix[index + 1].count(remaining - effortUnits) != 0) {
                result.push_back(effort);
                remaining -= effortUnits;
                chosen = true;
                break;
            }
        }
        if (!chosen) {
            return std::nullopt;
        }
    }
    return remaining == 0 ? std::optional<std::vector<core::Duration>>(std::move(result)) : std::nullopt;
}

struct Option {
    core::Duration effort;
    std::int64_t costUnits{0};
    double benefit{0.0};
};

struct Segment {
    std::string groupId; // empty for an ordinary candidate
    std::vector<const AllocationCandidate*> members;
};

} // namespace

AllocationResult solveGroupedMarginal(const AllocationProblem& problem, const BenefitFunction& benefit,
                                      const GroupBenefitFunction& groupBenefit)
{
    if (const auto status = validateProblem(problem); !status) {
        AllocationResult result;
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = status.error().describe();
        return result;
    }
    if (!benefit) {
        AllocationResult result;
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "benefit function is empty";
        return result;
    }

    bool hasGroups = false;
    for (const auto& candidate : problem.candidates) {
        hasGroups = hasGroups || grouped(candidate);
    }
    if (!hasGroups) {
        return solveMarginal(problem, benefit);
    }
    if (!groupBenefit) {
        AllocationResult result;
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "grouped candidates require a group benefit function";
        return result;
    }

    std::map<std::string, core::Duration> allocation;
    core::Duration used{};
    for (const auto& candidate : problem.candidates) {
        allocation[candidate.id] = candidate.effectiveMinimum();
        used += candidate.effectiveMinimum();
    }
    if (used > problem.budget) {
        return infeasible(problem, "mandatory minimum allocations exceed the available budget");
    }

    for (;;) {
        const auto totals = groupTotals(problem, allocation);
        const AllocationCandidate* best = nullptr;
        double bestRate = -std::numeric_limits<double>::infinity();
        for (const auto& candidate : problem.candidates) {
            const core::Duration current = allocation[candidate.id];
            if (current + candidate.increment > candidate.maximum) {
                continue;
            }
            if (used + candidate.increment > problem.budget) {
                continue;
            }
            double delta = 0.0;
            if (grouped(candidate)) {
                const core::Duration total = totals.at(candidate.groupId);
                const double before = groupBenefit(candidate.groupId, total);
                const double after = groupBenefit(candidate.groupId, total + candidate.increment);
                delta = after - before;
            } else {
                delta = benefit(candidate, current + candidate.increment) - benefit(candidate, current);
            }
            if (!std::isfinite(delta)) {
                AllocationResult result;
                result.status = core::SolverStatus::InvalidInput;
                result.statusDetail = "benefit function returned a non-finite marginal value for " + candidate.id;
                return result;
            }
            const double rate = delta / candidate.increment.minutes();
            if (rate <= problem.tolerance) {
                continue;
            }
            const bool better = best == nullptr || rate > bestRate + problem.tolerance ||
                                (std::fabs(rate - bestRate) <= problem.tolerance && candidate.id < best->id);
            if (better) {
                best = &candidate;
                bestRate = rate;
            }
        }
        if (best == nullptr) {
            break;
        }
        allocation[best->id] += best->increment;
        used += best->increment;
    }

    return report(problem, allocation, benefit, groupBenefit, core::SolverStatus::FeasibleHeuristic,
                  "group-aware greedy allocation: a shared group benefit need not be concave, so this is a heuristic; "
                  "use the grouped dynamic program for an exact result");
}

AllocationResult solveGroupedDynamicProgram(const AllocationProblem& problem, const BenefitFunction& benefit,
                                            const GroupBenefitFunction& groupBenefit, std::size_t maxStates)
{
    if (const auto status = validateProblem(problem); !status) {
        AllocationResult result;
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = status.error().describe();
        return result;
    }
    if (!benefit) {
        AllocationResult result;
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "benefit function is empty";
        return result;
    }
    if (problem.candidates.empty()) {
        AllocationResult result;
        result.status = core::SolverStatus::ProvenOptimal;
        result.statusDetail = "no candidates";
        return result;
    }

    bool hasGroups = false;
    std::map<std::string, std::vector<const AllocationCandidate*>> groups;
    std::vector<const AllocationCandidate*> ordinary;
    for (const auto& candidate : problem.candidates) {
        if (grouped(candidate)) {
            hasGroups = true;
            groups[candidate.groupId].push_back(&candidate);
        } else {
            ordinary.push_back(&candidate);
        }
    }
    if (!hasGroups) {
        return solveDynamicProgram(problem, benefit, maxStates);
    }
    if (!groupBenefit) {
        AllocationResult result;
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "grouped candidates require a group benefit function";
        return result;
    }

    std::int64_t unit = 0;
    for (const auto& candidate : problem.candidates) {
        unit = std::gcd(unit, candidate.increment.seconds());
        unit = std::gcd(unit, candidate.effectiveMinimum().seconds());
    }
    if (unit <= 0) {
        unit = 1;
    }

    const std::int64_t capacity = problem.budget.seconds() / unit;
    const auto capacitySize = static_cast<std::size_t>(capacity + 1);

    std::vector<Segment> segments;
    for (const auto& [groupId, members] : groups) {
        segments.push_back(Segment{groupId, members});
    }
    for (const AllocationCandidate* candidate : ordinary) {
        segments.push_back(Segment{"", {candidate}});
    }

    if ((capacitySize) * (segments.size() + 1) > maxStates) {
        AllocationResult result;
        result.status = core::SolverStatus::NoFeasibleWithinLimit;
        result.statusDetail = "grouped dynamic-programming state space exceeds the configured limit";
        return result;
    }

    std::vector<std::vector<Option>> options(segments.size());
    for (std::size_t index = 0; index < segments.size(); ++index) {
        const Segment& segment = segments[index];
        if (segment.groupId.empty()) {
            const AllocationCandidate& candidate = *segment.members.front();
            for (core::Duration effort = candidate.effectiveMinimum(); effort <= candidate.maximum;
                 effort += candidate.increment) {
                const double value = benefit(candidate, effort);
                if (!std::isfinite(value)) {
                    AllocationResult result;
                    result.status = core::SolverStatus::InvalidInput;
                    result.statusDetail = "benefit function returned a non-finite value for " + candidate.id;
                    return result;
                }
                options[index].push_back(Option{effort, effort.seconds() / unit, value});
            }
        } else {
            const std::set<std::int64_t> totals = achievableUnits(segment.members, unit);
            for (const std::int64_t total : totals) {
                if (total > capacity) {
                    continue;
                }
                const core::Duration effort = core::Duration::fromSeconds(total * unit);
                const double value = groupBenefit(segment.groupId, effort);
                if (!std::isfinite(value)) {
                    AllocationResult result;
                    result.status = core::SolverStatus::InvalidInput;
                    result.statusDetail =
                        "group benefit function returned a non-finite value for group " + segment.groupId;
                    return result;
                }
                options[index].push_back(Option{effort, total, value});
            }
        }
        if (options[index].empty()) {
            return infeasible(problem, "no allocation satisfies the mandatory minimums within the budget");
        }
    }

    std::vector<double> previous(capacitySize, kNegInf);
    std::vector<double> current(capacitySize, kNegInf);
    std::vector<std::vector<int>> choices(segments.size(), std::vector<int>(capacitySize, -1));
    previous[0] = 0.0;

    for (std::size_t index = 0; index < segments.size(); ++index) {
        std::fill(current.begin(), current.end(), kNegInf);
        for (std::size_t budget = 0; budget < capacitySize; ++budget) {
            if (previous[budget] == kNegInf) {
                continue;
            }
            for (std::size_t option = 0; option < options[index].size(); ++option) {
                const auto next = budget + static_cast<std::size_t>(options[index][option].costUnits);
                if (next >= capacitySize) {
                    break;
                }
                const double value = previous[budget] + options[index][option].benefit;
                if (value > current[next] + problem.tolerance) {
                    current[next] = value;
                    choices[index][next] = static_cast<int>(option);
                }
            }
        }
        previous.swap(current);
    }

    std::size_t bestCapacity = capacitySize;
    double bestValue = kNegInf;
    for (std::size_t budget = 0; budget < capacitySize; ++budget) {
        if (previous[budget] > bestValue + problem.tolerance) {
            bestValue = previous[budget];
            bestCapacity = budget;
        }
    }
    if (bestCapacity == capacitySize || bestValue == kNegInf) {
        return infeasible(problem, "no allocation satisfies the mandatory minimums within the budget");
    }

    std::vector<core::Duration> segmentEffort(segments.size());
    std::size_t budget = bestCapacity;
    for (std::size_t index = segments.size(); index-- > 0;) {
        const int option = choices[index][budget];
        if (option < 0) {
            AllocationResult result;
            result.status = core::SolverStatus::InvalidInput;
            result.statusDetail = "grouped allocation reconstruction failed";
            return result;
        }
        const Option& chosen = options[index][static_cast<std::size_t>(option)];
        segmentEffort[index] = chosen.effort;
        budget -= static_cast<std::size_t>(chosen.costUnits);
    }

    std::map<std::string, core::Duration> allocation;
    for (std::size_t index = 0; index < segments.size(); ++index) {
        const Segment& segment = segments[index];
        if (segment.groupId.empty()) {
            allocation[segment.members.front()->id] = segmentEffort[index];
            continue;
        }
        const auto distributed = distributeGroupTotal(segment.members, segmentEffort[index], unit);
        if (!distributed) {
            AllocationResult result;
            result.status = core::SolverStatus::InvalidInput;
            result.statusDetail = "group total could not be distributed among its members";
            return result;
        }
        for (std::size_t member = 0; member < segment.members.size(); ++member) {
            allocation[segment.members[member]->id] = (*distributed)[member];
        }
    }

    AllocationResult result =
        report(problem, allocation, benefit, groupBenefit, core::SolverStatus::ProvenOptimal,
               "exact grouped multiple-choice knapsack: each group benefit is evaluated once on the group total");

    for (std::size_t budgetIndex = 0; budgetIndex < capacitySize; ++budgetIndex) {
        if (previous[budgetIndex] != kNegInf) {
            result.valueFunction.emplace_back(
                core::Duration::fromSeconds(static_cast<std::int64_t>(budgetIndex) * unit), previous[budgetIndex]);
        }
    }
    return result;
}

} // namespace equilorien::allocation
