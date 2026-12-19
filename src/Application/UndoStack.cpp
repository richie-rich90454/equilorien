#include "Application/UndoStack.h"

namespace equilorien::application {

UndoStack::UndoStack(std::size_t depthLimit) : depthLimit_(depthLimit == 0 ? 1 : depthLimit) {}

core::Status UndoStack::fail(core::ErrorCode code, const std::string& message)
{
    return core::Status{core::makeError(code, message, "undo stack")};
}

core::Status UndoStack::execute(std::unique_ptr<Command> command)
{
    if (!command) {
        return fail(core::ErrorCode::InvalidArgument, "command is null");
    }
    const bool undoable = command->supportsUndo();
    const auto status = command->execute();
    if (!status) {
        return status;
    }

    redo_.clear();
    if (undoable) {
        undo_.push_back(std::move(command));
        if (undo_.size() > depthLimit_) {
            undo_.erase(undo_.begin());
        }
    } else {
        // The history cannot be replayed across an action that has no inverse.
        undo_.clear();
    }
    revision_ = revision_.next();
    return {};
}

core::Status UndoStack::executeIfCurrent(std::unique_ptr<Command> command, StateRevision expected)
{
    if (expected != revision_) {
        return fail(
            core::ErrorCode::StaleResult,
            "workspace state changed since this action was prepared");
    }
    return execute(std::move(command));
}

core::Status UndoStack::undo()
{
    if (undo_.empty()) {
        return fail(core::ErrorCode::InvalidArgument, "nothing to undo");
    }
    auto command = std::move(undo_.back());
    undo_.pop_back();
    const auto status = command->undo();
    if (!status) {
        // Keep the command so that the user can retry or inspect the failure.
        undo_.push_back(std::move(command));
        return status;
    }
    redo_.push_back(std::move(command));
    revision_ = revision_.next();
    return {};
}

core::Status UndoStack::redo()
{
    if (redo_.empty()) {
        return fail(core::ErrorCode::InvalidArgument, "nothing to redo");
    }
    auto command = std::move(redo_.back());
    redo_.pop_back();
    const auto status = command->execute();
    if (!status) {
        redo_.push_back(std::move(command));
        return status;
    }
    undo_.push_back(std::move(command));
    revision_ = revision_.next();
    return {};
}

std::optional<std::string> UndoStack::undoLabel() const
{
    if (undo_.empty()) {
        return std::nullopt;
    }
    return undo_.back()->label();
}

std::optional<std::string> UndoStack::redoLabel() const
{
    if (redo_.empty()) {
        return std::nullopt;
    }
    return redo_.back()->label();
}

void UndoStack::reset(StateRevision revision)
{
    undo_.clear();
    redo_.clear();
    revision_ = revision;
}

} // namespace equilorien::application
