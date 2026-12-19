#pragma once

#include "Coordination/Ids.h"
#include "Core/Result.h"
#include "Core/Time.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::coordination {

using core::Duration;
using core::Interval;
using core::Status;

struct Room {
    RoomId id;
    std::string name;
    int capacity{0};
    std::string location;
    Duration setupTime{};
    std::vector<std::string> features;
    // Empty means unrestricted; otherwise the room is only usable inside one
    // of these windows.
    std::vector<Interval> availabilityWindows;
};

struct ResourceBooking {
    RoomId room;
    Interval interval;
    std::string purpose;
};

struct RoomRequest {
    Interval interval;
    int attendees{1};
    std::optional<std::string> location;
    std::vector<std::string> requiredFeatures;
};

struct RoomAssignment {
    RoomId room;
    Interval reservedInterval;
    Duration setupTime;
    std::vector<std::string> reasons;
};

struct RoomConflict {
    RoomId room;
    Interval interval;
    std::vector<ResourceBooking> overlapping;
    std::string explanation;
};

// Picks the first eligible room in declaration order. Setup time is reserved
// before the meeting. A failure explains why no room was eligible.
[[nodiscard]] core::Result<RoomAssignment> assignRoom(const RoomRequest& request, const std::vector<Room>& rooms,
                                                     const std::vector<ResourceBooking>& bookings);

// Related to concurrent usage: overlapping bookings for the same room.
[[nodiscard]] std::vector<RoomConflict> detectRoomConflicts(const std::vector<ResourceBooking>& bookings);

} // namespace equilorien::coordination
