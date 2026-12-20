#pragma once

#include "Core/Result.h"

#include <functional>
#include <string>
#include <utility>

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

// A command built from two callables. Used by the desktop facade to route an
// existing operation and its exact inverse through the undo stack without a
// class per operation.
class LambdaCommand final : public Command {
public:
    LambdaCommand(std::string label, std::function<core::Status()> execute,
                  std::function<core::Status()> undo, bool supportsUndo = true)
        : label_(std::move(label)), execute_(std::move(execute)), undo_(std::move(undo)),
          supportsUndo_(supportsUndo)
    {
    }

    [[nodiscard]] std::string label() const override { return label_; }

    core::Status execute() override
    {
        if (!execute_) {
            return core::Status{core::makeError(core::ErrorCode::Internal, "the command has no action", label_)};
        }
        return execute_();
    }

    core::Status undo() override
    {
        if (!undo_) {
            return core::Status{core::makeError(core::ErrorCode::Internal, "the command cannot be undone", label_)};
        }
        return undo_();
    }

    [[nodiscard]] bool supportsUndo() const noexcept override { return supportsUndo_; }

private:
    std::string label_;
    std::function<core::Status()> execute_;
    std::function<core::Status()> undo_;
    bool supportsUndo_;
};

} // namespace equilorien::application
