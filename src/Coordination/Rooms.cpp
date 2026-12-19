#include "Coordination/Rooms.h"

#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <string>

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

} // namespace equilorien::coordination
