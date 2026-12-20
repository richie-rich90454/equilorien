#pragma once

#include "Core/Time.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>

namespace equilorien::scheduling {

// Computational budget of a planning run (PLAN.md section 55).
enum class SolverMode { Immediate, Interactive, Extended, Thorough, Reference };

[[nodiscard]] inline const char* toString(SolverMode mode)
{
    switch (mode) {
    case SolverMode::Immediate: return "immediate";
    case SolverMode::Interactive: return "interactive";
    case SolverMode::Extended: return "extended";
    case SolverMode::Thorough: return "thorough";
    case SolverMode::Reference: return "reference";
    }
    return "interactive";
}

// Cooperative cancellation. Accepts either a C++20 stop_token or a shared
// atomic flag, so a caller can cancel from another thread without joining.
class CancellationToken {
public:
    CancellationToken() = default;
    explicit CancellationToken(std::stop_token token) : token_(std::move(token)) {}

    static CancellationToken fromFlag(std::shared_ptr<std::atomic_bool> flag)
    {
        CancellationToken token;
        token.flag_ = std::move(flag);
        return token;
    }

    [[nodiscard]] bool requested() const
    {
        if (token_.stop_requested()) {
            return true;
        }
        return flag_ != nullptr && flag_->load(std::memory_order_relaxed);
    }

    [[nodiscard]] const std::shared_ptr<std::atomic_bool>& flag() const noexcept { return flag_; }
    [[nodiscard]] std::stop_token stopToken() const noexcept { return token_; }

private:
    std::stop_token token_;
    std::shared_ptr<std::atomic_bool> flag_;
};

struct SolverProgress {
    std::string phase;
    int step{0};
    int total{0};
    double bestCost{0.0};
    bool hasBest{false};
};

using ProgressCallback = std::function<void(const SolverProgress&)>;

struct SolverBudget {
    SolverMode mode{SolverMode::Interactive};
    // Wall-clock deadline. Empty means only the mode's iteration limits apply.
    std::optional<core::Instant> deadline;
    CancellationToken cancellation;
    ProgressCallback progress;
    // Zero means "use the mode default".
    int maxIterations{0};
    int maxNodes{0};

    [[nodiscard]] static SolverBudget forMode(SolverMode value)
    {
        SolverBudget budget;
        budget.mode = value;
        switch (value) {
        case SolverMode::Immediate:
            budget.maxIterations = 1;
            budget.maxNodes = 100;
            break;
        case SolverMode::Interactive:
            budget.maxIterations = 1'000;
            budget.maxNodes = 10'000;
            break;
        case SolverMode::Extended:
            budget.maxIterations = 10'000;
            budget.maxNodes = 100'000;
            break;
        case SolverMode::Thorough:
            budget.maxIterations = 100'000;
            budget.maxNodes = 1'000'000;
            break;
        case SolverMode::Reference:
            budget.maxIterations = 1'000'000;
            budget.maxNodes = 10'000'000;
            break;
        }
        return budget;
    }

    [[nodiscard]] bool cancelled() const { return cancellation.requested(); }

    [[nodiscard]] bool expiredAt(core::Instant now) const
    {
        return deadline.has_value() && now >= *deadline;
    }

    [[nodiscard]] int iterationLimit() const
    {
        return maxIterations > 0 ? maxIterations : forMode(mode).maxIterations;
    }

    [[nodiscard]] int nodeLimit() const
    {
        return maxNodes > 0 ? maxNodes : forMode(mode).maxNodes;
    }

    void report(const SolverProgress& progressValue) const
    {
        if (progress) {
            progress(progressValue);
        }
    }
};

// A result remembers which source revision it was computed from. A result from
// an outdated revision must not overwrite newer state; it is reported Stale.
template <typename T>
struct Revisioned {
    T value;
    std::uint64_t sourceRevision{0};
};

[[nodiscard]] inline bool isStale(std::uint64_t resultRevision, std::uint64_t currentRevision)
{
    return resultRevision != currentRevision;
}

// Keeps the best candidate seen so far. Used by every bounded search so a
// cancelled or exhausted run still returns its best validated result.
template <typename Candidate>
class BestCandidate {
public:
    void consider(Candidate candidate, double cost)
    {
        if (!best_ || cost < bestCost_) {
            best_ = std::move(candidate);
            bestCost_ = cost;
            ++updates_;
        }
    }

    [[nodiscard]] bool hasValue() const noexcept { return best_.has_value(); }
    [[nodiscard]] const Candidate& value() const { return *best_; }
    [[nodiscard]] Candidate take() { return std::move(*best_); }
    [[nodiscard]] double cost() const noexcept { return bestCost_; }
    [[nodiscard]] int updates() const noexcept { return updates_; }

private:
    std::optional<Candidate> best_;
    double bestCost_{0.0};
    int updates_{0};
};

} // namespace equilorien::scheduling
