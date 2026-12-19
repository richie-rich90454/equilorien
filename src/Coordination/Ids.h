#pragma once

#include "Core/Types.h"

#include <string>
#include <utility>

namespace equilorien::coordination {

struct ParticipantTag;
struct GroupTag;
struct RoomTag;

// Coordination entities are identified by opaque stable ids. Participants have
// no account: the id is a local record identity, not a login.
using ParticipantId = core::StrongId<ParticipantTag>;
using GroupId = core::StrongId<GroupTag>;
using RoomId = core::StrongId<RoomTag>;

[[nodiscard]] inline ParticipantId participantId(std::string value)
{
    return ParticipantId(std::move(value));
}

[[nodiscard]] inline GroupId groupId(std::string value)
{
    return GroupId(std::move(value));
}

[[nodiscard]] inline RoomId roomId(std::string value)
{
    return RoomId(std::move(value));
}

} // namespace equilorien::coordination
