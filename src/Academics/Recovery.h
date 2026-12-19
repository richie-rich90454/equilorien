#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

// Every recovery arrangement the specification names. They are kept distinct
// because "highest retained" and "most recent" can produce different grades
// from the same attempts.
enum class RecoveryKind {
    None,
    FullRetake,
    Partial,
    HighestRetained,
    MostRecent,
    Average,
    Replacement,
    Capped,
    Correction,
    Conditional,
    TeacherApproval,
    LimitedAttempts,
    Unlimited,
    AlternativeAssignment,
    Extension,
    Resubmission,
    Unknown
};

struct RecoveryPolicy {
    RecoveryKind kind{RecoveryKind::None};
    bool eligible{false};
    std::optional<int> maxAttempts;
    std::optional<core::Instant> windowStart;
    std::optional<core::Instant> windowEnd;

    // Share of the gap between the original and the best retake that a
    // partial recovery keeps, 0..1.
    double partialWeight{0.5};
    // Ceiling applied by Capped recovery.
    std::optional<double> capPercent;
    bool requiresApproval{false};
    core::Duration effort;
    core::Metric<double> expectedOutcomePercent;
};

struct RecoveryAttempt {
    double score{0.0};
    double maxScore{100.0};
    core::Instant recordedAt{};
    bool approved{true};
    bool correction{false};
    bool alternativeAssignment{false};
    bool resubmission{false};
};

// The evaluated recovery result. countedAttempts indexes the input attempts
// so that no attempt is silently counted twice.
struct RecoveryOutcome {
    std::optional<double> effectivePercent;
    std::vector<std::size_t> countedAttempts;
    bool capApplied{false};
    bool awaitingApproval{false};
    bool outsideWindow{false};
    std::optional<int> attemptsRemaining;
    std::string note;
};

// Applies the policy to the recorded attempts. Attempts are ordered by their
// recorded time internally; the caller does not have to sort them.
[[nodiscard]] core::Result<RecoveryOutcome> evaluateRecovery(
    const RecoveryPolicy& policy,
    const std::vector<RecoveryAttempt>& attempts,
    std::optional<core::Instant> now = std::nullopt);

[[nodiscard]] const char* toString(RecoveryKind kind) noexcept;

} // namespace equilorien::academics
