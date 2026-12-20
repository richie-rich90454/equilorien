#pragma once

#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::application {

// Deterministic quick capture. It extracts only what it recognizes and leaves
// everything else in the title for the user to edit. It never guesses silently:
// recognized elements are shown for confirmation before a responsibility is
// created.
struct CapturedDraft {
    std::string title;
    std::optional<std::string> typeHint;
    std::optional<core::LocalDate> date;
    std::optional<core::LocalTime> time;
    std::optional<core::Duration> duration;
    std::optional<core::LocalDate> deadline;
    std::vector<std::string> notes;

    [[nodiscard]] bool hasRecognizedField() const
    {
        return typeHint.has_value() || date.has_value() || time.has_value() || duration.has_value() ||
               deadline.has_value();
    }
};

// `today` anchors relative expressions such as "tomorrow" and weekdays.
[[nodiscard]] CapturedDraft parseQuickCapture(const std::string& text, core::LocalDate today);

} // namespace equilorien::application
