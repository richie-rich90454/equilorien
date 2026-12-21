#pragma once

#include "Application/StateRevision.h"
#include "Core/Result.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace equilorien::application {

// Cooperative cancellation shared with a running job. A job checks
// requested() at its own safe points; the runner never kills a thread.
class JobCancellation {
public:
    void request() noexcept { cancelled_.store(true, std::memory_order_relaxed); }
    [[nodiscard]] bool requested() const noexcept { return cancelled_.load(std::memory_order_relaxed); }

private:
    std::atomic<bool> cancelled_{false};
};

// Progress reported by a job. Values are clamped to [0, 1] and never move
// backwards, so a late report from an older stage cannot regress the display.
class JobProgress {
public:
    void report(double fraction, std::string detail = {});
    [[nodiscard]] double fraction() const;
    [[nodiscard]] std::string detail() const;

private:
    mutable std::mutex mutex_;
    double fraction_{0.0};
    std::string detail_;
};

// Everything the job was computed from. `description` is the input snapshot
// (for example a planning snapshot hash); `revision` is the workspace revision
// it was taken at.
struct JobSnapshot {
    StateRevision revision;
    std::string description;
};

// Handed to the job's work function.
struct JobContext {
    JobCancellation& cancellation;
    JobProgress& progress;
    const JobSnapshot& snapshot;
};

enum class JobState {
    Running,
    Completed,
    Cancelled,
    Failed
};

struct JobError {
    core::ErrorCode code{core::ErrorCode::Internal};
    std::string message;
};

template <typename T>
struct JobResult {
    JobState state{JobState::Running};
    std::optional<T> value;
    std::optional<JobError> error;
    JobSnapshot snapshot;
    double progress{0.0};

    [[nodiscard]] bool usable() const noexcept { return state == JobState::Completed && value.has_value(); }
};

// Applies a completed result only when it still belongs to the current
// revision. An outdated result is rejected with StaleResult and `apply` is
// never called, so it cannot be applied silently.
template <typename T, typename Apply>
core::Status applyIfCurrent(const JobResult<T>& result, StateRevision current, Apply&& apply)
{
    if (!result.usable()) {
        return core::Status{
            core::makeError(core::ErrorCode::InvalidArgument, "the job has no completed result", "job runner")};
    }
    if (result.snapshot.revision != current) {
        return core::Status{core::makeError(
            core::ErrorCode::StaleResult, "the result was computed from an outdated workspace revision", "job runner")};
    }
    return std::forward<Apply>(apply)(*result.value);
}

class JobBase {
public:
    virtual ~JobBase() = default;
    [[nodiscard]] virtual JobState state() const = 0;
    virtual void cancel() = 0;
};

// A submitted unit of work. wait() blocks until the worker finished and
// returns the result; tryResult() never blocks.
template <typename T>
class Job final : public JobBase {
public:
    explicit Job(JobSnapshot snapshot) : snapshot_(std::move(snapshot)) {}

    [[nodiscard]] JobState state() const override
    {
        std::lock_guard lock(mutex_);
        return state_;
    }

    void cancel() override { cancellation_.request(); }

    [[nodiscard]] const JobSnapshot& snapshot() const noexcept { return snapshot_; }
    // Live progress while the job runs; monotonic and thread-safe.
    [[nodiscard]] double progress() const { return progress_.fraction(); }
    [[nodiscard]] std::string progressDetail() const { return progress_.detail(); }

    [[nodiscard]] JobResult<T> wait()
    {
        std::unique_lock lock(mutex_);
        done_.wait(lock, [this] { return state_ != JobState::Running; });
        return result_;
    }

    [[nodiscard]] std::optional<JobResult<T>> tryResult() const
    {
        std::lock_guard lock(mutex_);
        if (state_ == JobState::Running) {
            return std::nullopt;
        }
        return result_;
    }

    // Waits at most `timeout`; returns true when the job finished.
    [[nodiscard]] bool waitFor(std::chrono::milliseconds timeout)
    {
        std::unique_lock lock(mutex_);
        return done_.wait_for(lock, timeout, [this] { return state_ != JobState::Running; });
    }

private:
    friend class JobRunner;

    void finishCancelled()
    {
        JobResult<T> result;
        result.snapshot = snapshot_;
        result.state = JobState::Cancelled;
        result.progress = progress_.fraction();
        {
            std::lock_guard lock(mutex_);
            result_ = std::move(result);
            state_ = result_.state;
        }
        done_.notify_all();
    }

    void run(const std::function<core::Result<T>(JobContext&)>& work)
    {
        JobResult<T> result;
        result.snapshot = snapshot_;
        if (cancellation_.requested()) {
            result.state = JobState::Cancelled;
        } else {
            JobContext context{cancellation_, progress_, snapshot_};
            try {
                core::Result<T> outcome = work(context);
                if (cancellation_.requested()) {
                    result.state = JobState::Cancelled;
                } else if (outcome) {
                    result.state = JobState::Completed;
                    result.value = outcome.take();
                } else {
                    result.state = JobState::Failed;
                    result.error = JobError{outcome.error().code, outcome.error().describe()};
                }
            } catch (const std::exception& exception) {
                result.state = JobState::Failed;
                result.error = JobError{core::ErrorCode::Internal, exception.what()};
            } catch (...) {
                result.state = JobState::Failed;
                result.error = JobError{core::ErrorCode::Internal, "unknown exception"};
            }
        }
        result.progress = progress_.fraction();
        {
            std::lock_guard lock(mutex_);
            result_ = std::move(result);
            state_ = result_.state;
        }
        done_.notify_all();
    }

    JobSnapshot snapshot_;
    JobCancellation cancellation_;
    JobProgress progress_;
    mutable std::mutex mutex_;
    std::condition_variable done_;
    JobResult<T> result_;
    JobState state_{JobState::Running};
};

// Bounded pool for expensive work (plan optimization, scenario comparison,
// imports, backup verification, historical analysis). The number of worker
// threads is fixed at construction; submitting never creates a thread.
class JobRunner {
public:
    explicit JobRunner(std::size_t workerCount = 2);
    ~JobRunner();

    JobRunner(const JobRunner&) = delete;
    JobRunner& operator=(const JobRunner&) = delete;

    [[nodiscard]] std::size_t workerCount() const noexcept { return workers_.size(); }

    template <typename T>
    std::shared_ptr<Job<T>> submit(JobSnapshot snapshot, std::function<core::Result<T>(JobContext&)> work)
    {
        auto job = std::make_shared<Job<T>>(std::move(snapshot));
        bool refused = false;
        {
            std::lock_guard lock(mutex_);
            jobs_.push_back(job);
            if (stopping_) {
                refused = true;
            } else {
                tasks_.push_back([job, work = std::move(work)] { job->run(work); });
            }
        }
        if (refused) {
            job->finishCancelled();
            return job;
        }
        ready_.notify_one();
        return job;
    }

    // Requests cancellation of every outstanding job and waits for the
    // workers to finish their current unit.
    void shutdown();

private:
    void workLoop();

    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::function<void()>> tasks_;
    std::vector<std::weak_ptr<JobBase>> jobs_;
    std::vector<std::thread> workers_;
    bool stopping_{false};
};

} // namespace equilorien::application
