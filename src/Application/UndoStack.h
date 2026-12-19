#pragma once

#include "Application/Command.h"
#include "Application/StateRevision.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::application {

class UndoStack {
public:
    explicit UndoStack(std::size_t depthLimit = 200);

    // Executes the command and records it when it supports undo. A
    // non-undoable command clears the history so that undoing past it is
    // impossible rather than incorrect.
    [[nodiscard]] core::Status execute(std::unique_ptr<Command> command);

    // Refuses to run when the workspace has changed since the command was
    // prepared against `expected`.
    [[nodiscard]] core::Status executeIfCurrent(
        std::unique_ptr<Command> command,
        StateRevision expected);

    [[nodiscard]] core::Status undo();
    [[nodiscard]] core::Status redo();

    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    [[nodiscard]] std::optional<std::string> undoLabel() const;
    [[nodiscard]] std::optional<std::string> redoLabel() const;

    [[nodiscard]] StateRevision revision() const noexcept { return revision_; }

    // Called on workspace switch or after an external change.
    void reset(StateRevision revision = StateRevision::initial());

private:
    [[nodiscard]] core::Status fail(core::ErrorCode code, const std::string& message);

    std::vector<std::unique_ptr<Command>> undo_;
    std::vector<std::unique_ptr<Command>> redo_;
    StateRevision revision_{StateRevision::initial()};
    std::size_t depthLimit_;
};

} // namespace equilorien::application
