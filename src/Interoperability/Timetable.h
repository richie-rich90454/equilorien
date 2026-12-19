#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Interoperability/Json.h"
#include "Interoperability/Ocr.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace equilorien::interoperability {

// ISO weekday is used throughout: 1 = Monday ... 7 = Sunday.

struct DayColumn {
    int weekday{1};
    double xBegin{0.0};
    double xEnd{0.0};
};

struct TimeRow {
    core::LocalTime time;
    double yBegin{0.0};
    double yEnd{0.0};
};

// Grid geometry recovered from OCR lines. Incomplete or conflicting geometry
// is reported through notes and requiresUserAssistance; it is never resolved
// by guessing.
struct TimetableLayout {
    std::vector<DayColumn> dayColumns;
    std::vector<TimeRow> timeRows;
    std::vector<std::string> notes;
    bool requiresUserAssistance{false};

    [[nodiscard]] bool complete() const noexcept;
    // Only when exactly one day column covers x.
    [[nodiscard]] std::optional<int> weekdayAt(double x) const;
    // Only when exactly one time row covers y.
    [[nodiscard]] const TimeRow* rowAt(double y) const;
};

// Finds day columns and time rows in OCR lines. A line with several day labels
// cannot be split into columns without word geometry, so it is reported.
[[nodiscard]] TimetableLayout detectTimetableLayout(const std::vector<OcrLine>& lines);

enum class CandidateState { Proposed, Confirmed, Rejected };

[[nodiscard]] const char* toString(CandidateState state);
[[nodiscard]] std::optional<CandidateState> parseCandidateState(std::string_view text);

// One extracted commitment. It is always a proposal until a human confirms
// it. Missing weekday, start or end stays missing.
struct TimetableCandidate {
    std::string id;
    std::optional<int> weekday; // ISO 1..7; nullopt when the column is unresolved
    std::optional<core::LocalTime> start;
    std::optional<core::LocalTime> end;
    std::string title;
    std::string sourceLine;
    std::optional<double> confidence;
    std::vector<std::string> ambiguityFlags;
    CandidateState state{CandidateState::Proposed};

    // Only a confirmed, fully specified candidate is authoritative.
    [[nodiscard]] bool isAuthoritative() const noexcept;

    friend bool operator==(const TimetableCandidate&, const TimetableCandidate&) = default;
};

struct TimetableDetection {
    std::vector<TimetableCandidate> candidates;
    std::vector<std::string> notes;
    bool requiresUserAssistance{false};
};

// Recognizes candidate commitments from OCR lines. A cell with several
// plausible times yields several flagged candidates; a cell with a single time
// keeps its end unknown instead of assuming one.
[[nodiscard]] TimetableDetection recognizeTimetable(const std::vector<OcrLine>& lines,
                                                    const TimetableLayout& layout = {});

// Review state machine: extraction only ever proposes. confirm requires a
// weekday, start and end. edit always returns the candidate to Proposed so it
// must be confirmed again.
class TimetableReview {
public:
    explicit TimetableReview(std::vector<TimetableCandidate> candidates);

    [[nodiscard]] const std::vector<TimetableCandidate>& candidates() const noexcept { return candidates_; }

    [[nodiscard]] core::Status confirm(std::size_t index);
    [[nodiscard]] core::Status reject(std::size_t index);
    [[nodiscard]] core::Status edit(std::size_t index, TimetableCandidate updated);

    // Only confirmed and fully specified candidates.
    [[nodiscard]] std::vector<TimetableCandidate> authoritative() const;
    [[nodiscard]] std::vector<TimetableCandidate> proposed() const;

private:
    std::vector<TimetableCandidate> candidates_;
};

// Structured preview exchanged with the Qt layer. It carries text and
// geometry only: no image bytes and no external references.
struct TimetablePreview {
    std::string sourceDescription;
    std::string engineName;
    std::vector<OcrLine> lines;
    std::vector<TimetableCandidate> candidates;
    std::vector<std::string> notes;
    bool requiresUserAssistance{false};

    [[nodiscard]] JsonValue toJson() const;
    [[nodiscard]] static core::Result<TimetablePreview> fromJson(const JsonValue& value);

    friend bool operator==(const TimetablePreview&, const TimetablePreview&) = default;
};

// Full local pipeline: OCR, layout detection, candidate extraction. The
// result is a preview, never authoritative data.
[[nodiscard]] core::Result<TimetablePreview> ingestTimetableImage(const OcrEngine& engine,
                                                                  std::string_view imagePath,
                                                                  std::string sourceDescription);

} // namespace equilorien::interoperability
