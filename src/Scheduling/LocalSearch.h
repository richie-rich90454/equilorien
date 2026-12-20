#pragma once

#include "Scheduling/Scheduler.h"
#include "Scheduling/SolverBudget.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace equilorien::scheduling {

enum class LocalMoveKind {
    Insert,
    Remove,
    Swap,
    Shift,
    Split,
    Merge,
    Reallocate
};

[[nodiscard]] const char* toString(LocalMoveKind kind);

struct LocalSearchOptions {
    SolverBudget budget;
    // Recorded in the result. It deterministically breaks ties between moves
    // that score equally, so a run is reproducible.
    std::uint64_t seed{0x9e3779b97f4a7c15ULL};
    int maxIterations{256};
    std::chrono::minutes granularity{15};
    bool allowInsert{true};
    bool allowRemove{true};
    bool allowSwap{true};
    bool allowShift{true};
    bool allowSplit{true};
    bool allowMerge{true};
    bool allowReallocate{true};
};

struct LocalMove {
    LocalMoveKind kind{LocalMoveKind::Shift};
    std::string sessionId;
    std::string otherSessionId;
    std::string activityId;
};

struct LocalSearchResult {
    Plan plan;
    core::SolverStatus status{core::SolverStatus::FeasibleHeuristic};
    double initialCost{0.0};
    double finalCost{0.0};
    int acceptedMoves{0};
    int evaluatedMoves{0};
    std::uint64_t seed{0};
    // Local search never proves global optimality, so this stays false.
    bool provenOptimal{false};
    std::vector<LocalMove> moves;
    std::string terminationReason;
};

// Deterministic best-improvement local search over insert / remove / swap /
// shift / split / merge / reallocate. Every accepted candidate is re-validated
// independently; locked entries live in the input and are never touched. The
// lexicographic objective is (soft cost, unallocated minutes, session count).
[[nodiscard]] LocalSearchResult improveSchedule(const SchedulingInput& input, const Plan& initial,
                                                const LocalSearchOptions& options = {});

} // namespace equilorien::scheduling
