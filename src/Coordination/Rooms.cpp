#include "Coordination/Rooms.h"

#include "Coordination/Matching.h"
#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <map>
#include <numeric>
#include <string>
#include <vector>

namespace equilorien::coordination {

namespace {

bool hasFeature(const Room& room, const std::string& feature)
{
    return std::find(room.features.begin(), room.features.end(), feature) != room.features.end();
}

bool windowAllows(const Room& room, const Interval& reserved)
{
    if (room.availabilityWindows.empty()) {
        return true;
    }
    return std::any_of(room.availabilityWindows.begin(), room.availabilityWindows.end(),
                       [&](const Interval& window) { return covers(window, reserved); });
}

bool bookingOverlaps(const ResourceBooking& booking, const RoomId& room, const Interval& reserved)
{
    return booking.room == room && booking.interval.overlaps(reserved);
}

} // namespace

core::Result<RoomAssignment> assignRoom(const RoomRequest& request, const std::vector<Room>& rooms,
                                        const std::vector<ResourceBooking>& bookings)
{
    if (!isValidInterval(request.interval)) {
        return core::makeError(core::ErrorCode::InvalidArgument, "meeting interval must have a positive length");
    }
    if (request.attendees < 1) {
        return core::makeError(core::ErrorCode::InvalidArgument, "at least one attendee is required");
    }

    for (const auto& room : rooms) {
        const Interval reserved(request.interval.begin() - std::chrono::seconds(room.setupTime.seconds()),
                                request.interval.end());
        if (room.capacity < request.attendees) {
            continue;
        }
        if (request.location && *request.location != room.location) {
            continue;
        }
        const bool featuresOk = std::all_of(request.requiredFeatures.begin(), request.requiredFeatures.end(),
                                           [&](const std::string& feature) { return hasFeature(room, feature); });
        if (!featuresOk) {
            continue;
        }
        if (!windowAllows(room, reserved)) {
            continue;
        }
        const bool booked = std::any_of(bookings.begin(), bookings.end(),
                                        [&](const ResourceBooking& booking) { return bookingOverlaps(booking, room.id, reserved); });
        if (booked) {
            continue;
        }

        RoomAssignment assignment{room.id, reserved, room.setupTime, {}};
        assignment.reasons.push_back("capacity " + std::to_string(room.capacity) + " >= " + std::to_string(request.attendees));
        if (request.location) {
            assignment.reasons.push_back("located at " + room.location);
        }
        if (!room.setupTime.isZero()) {
            assignment.reasons.push_back("reserves " + std::to_string(room.setupTime.minutes()) + " minutes of setup");
        }
        assignment.reasons.push_back("no overlapping booking");
        return assignment;
    }

    return core::makeError(core::ErrorCode::NotFound,
                           "no room satisfies capacity, location, features, availability and booking constraints");
}

std::vector<RoomConflict> detectRoomConflicts(const std::vector<ResourceBooking>& bookings)
{
    std::vector<RoomConflict> conflicts;
    for (std::size_t i = 0; i < bookings.size(); ++i) {
        for (std::size_t j = i + 1; j < bookings.size(); ++j) {
            const auto& left = bookings[i];
            const auto& right = bookings[j];
            if (left.room != right.room || !left.interval.overlaps(right.interval)) {
                continue;
            }
            const auto overlap = left.interval.intersection(right.interval);
            RoomConflict conflict;
            conflict.room = left.room;
            conflict.interval = overlap.value_or(left.interval);
            conflict.overlapping = {left, right};
            conflict.explanation = "room " + left.room.value() + " is booked twice during the same interval: \""
                                   + left.purpose + "\" and \"" + right.purpose + "\"";
            conflicts.push_back(std::move(conflict));
        }
    }
    return conflicts;
}

RoomAllocation assignRoomsGlobally(const std::vector<RoomRequest>& requests, const std::vector<Room>& rooms,
                                   const std::vector<ResourceBooking>& bookings)
{
    RoomAllocation result;
    result.assignments.resize(requests.size());
    if (requests.empty()) {
        result.status = core::SolverStatus::ProvenOptimal;
        result.matchingOptimal = true;
        result.bound = "nothing to assign";
        return result;
    }
    if (rooms.empty()) {
        for (std::size_t index = 0; index < requests.size(); ++index) {
            result.unassigned.push_back(index);
        }
        result.status = core::SolverStatus::NoFeasibleWithinLimit;
        result.matchingOptimal = true;
        result.bound = "no rooms exist";
        return result;
    }

    // Competition components: requests whose intervals overlap transitively.
    std::vector<int> parent(requests.size());
    std::iota(parent.begin(), parent.end(), 0);
    const auto findRoot = [&parent](int value) {
        while (parent[static_cast<std::size_t>(value)] != value) {
            parent[static_cast<std::size_t>(value)] =
                parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(value)])];
            value = parent[static_cast<std::size_t>(value)];
        }
        return value;
    };
    for (std::size_t i = 0; i < requests.size(); ++i) {
        for (std::size_t j = i + 1; j < requests.size(); ++j) {
            if (!requests[i].interval.overlaps(requests[j].interval)) {
                continue;
            }
            const int left = findRoot(static_cast<int>(i));
            const int right = findRoot(static_cast<int>(j));
            if (left != right) {
                parent[static_cast<std::size_t>(std::max(left, right))] =
                    std::min(left, right);
            }
        }
    }

    std::map<int, std::vector<std::size_t>> components;
    for (std::size_t index = 0; index < requests.size(); ++index) {
        components[findRoot(static_cast<int>(index))].push_back(index);
    }
    std::vector<int> componentOrder;
    for (const auto& [root, members] : components) {
        (void)members;
        componentOrder.push_back(root);
    }
    std::sort(componentOrder.begin(), componentOrder.end(), [&](int left, int right) {
        const auto& a = components.at(left);
        const auto& b = components.at(right);
        if (requests[a.front()].interval.begin() != requests[b.front()].interval.begin()) {
            return requests[a.front()].interval.begin() < requests[b.front()].interval.begin();
        }
        return left < right;
    });

    std::vector<ResourceBooking> working = bookings;
    bool allOptimal = true;
    for (const int root : componentOrder) {
        const std::vector<std::size_t>& members = components.at(root);

        MatchingProblem problem;
        problem.leftCount = static_cast<int>(members.size());
        problem.rightCount = static_cast<int>(rooms.size());
        problem.cost.assign(static_cast<std::size_t>(problem.leftCount)
                                * static_cast<std::size_t>(problem.rightCount),
                            MatchingProblem::kIneligible);

        for (int left = 0; left < problem.leftCount; ++left) {
            const RoomRequest& request = requests[members[static_cast<std::size_t>(left)]];
            for (int right = 0; right < problem.rightCount; ++right) {
                const Room& room = rooms[static_cast<std::size_t>(right)];
                const Interval interval(request.interval.begin()
                                            - std::chrono::seconds(room.setupTime.seconds()),
                                        request.interval.end());
                if (room.capacity < request.attendees) {
                    continue;
                }
                if (request.location && *request.location != room.location) {
                    continue;
                }
                const bool featuresOk =
                    std::all_of(request.requiredFeatures.begin(), request.requiredFeatures.end(),
                                [&](const std::string& feature) { return hasFeature(room, feature); });
                if (!featuresOk || !windowAllows(room, interval)) {
                    continue;
                }
                const bool booked = std::any_of(working.begin(), working.end(),
                                                [&](const ResourceBooking& booking) {
                                                    return bookingOverlaps(booking, room.id, interval);
                                                });
                if (booked) {
                    continue;
                }
                // Prefer the smallest sufficient room, the least setup and no
                // unneeded features.
                const long long cost =
                    static_cast<long long>(room.capacity - request.attendees) * 10
                    + static_cast<long long>(room.setupTime.minutes() * 2.0)
                    + static_cast<long long>(room.features.size());
                problem.cost[static_cast<std::size_t>(left) * problem.rightCount
                             + static_cast<std::size_t>(right)] = cost;
            }
        }

        const MatchingResult matching = solveMinCostMatching(problem);
        allOptimal = allOptimal && matching.optimal;
        for (int left = 0; left < problem.leftCount; ++left) {
            const std::size_t requestIndex = members[static_cast<std::size_t>(left)];
            const int right = matching.assignment[static_cast<std::size_t>(left)];
            if (right < 0) {
                result.unassigned.push_back(requestIndex);
                continue;
            }
            const Room& room = rooms[static_cast<std::size_t>(right)];
            const RoomRequest& request = requests[requestIndex];
            RoomAssignment assignment;
            assignment.room = room.id;
            assignment.reservedInterval =
                Interval(request.interval.begin() - std::chrono::seconds(room.setupTime.seconds()),
                         request.interval.end());
            assignment.setupTime = room.setupTime;
            assignment.reasons.push_back("globally assigned by min-cost matching");
            assignment.reasons.push_back("capacity " + std::to_string(room.capacity) + " >= "
                                         + std::to_string(request.attendees));
            result.assignments[requestIndex] = assignment;
            result.cost += problem.costAt(left, right);
            working.push_back(ResourceBooking{room.id, assignment.reservedInterval,
                                              "request " + std::to_string(requestIndex)});
        }
    }

    result.matchingOptimal = allOptimal;
    if (!result.unassigned.empty()) {
        result.status = core::SolverStatus::NoFeasibleWithinLimit;
        result.bound = "assigned " + std::to_string(requests.size() - result.unassigned.size()) + " of "
                       + std::to_string(requests.size())
                       + " requests; competition components were solved to optimality where possible, "
                         "but the component decomposition is a heuristic for the full problem";
    } else {
        result.status = core::SolverStatus::FeasibleWithBound;
        result.bound = "each competition component was solved by exact min-cost matching (cost "
                       + std::to_string(result.cost)
                       + "); cross-component room reuse makes this a bound, not a global optimum";
    }
    return result;
}

} // namespace equilorien::coordination
