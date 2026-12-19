#pragma once

#include "Core/Result.h"

#include <string>

namespace equilorien::application {

// A user-level change to the workspace. Commands are the only path through
// which authoritative data is modified.
class Command {
public:
    virtual ~Command() = default;

    [[nodiscard]] virtual std::string label() const = 0;
    [[nodiscard]] virtual core::Status execute() = 0;
    [[nodiscard]] virtual core::Status undo() = 0;

    // Commands with external side effects (a message actually sent, a
    // cancellation actually communicated) cannot be undone by restoring a
    // local row, so they must say so instead of pretending.
    [[nodiscard]] virtual bool supportsUndo() const noexcept { return true; }
};

} // namespace equilorien::application
