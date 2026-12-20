#include "Application/JobRunner.h"

#include <algorithm>
#include <cmath>
#include <exception>

namespace equilorien::application {

void JobProgress::report(double fraction, std::string detail)
{
    if (!std::isfinite(fraction)) {
        fraction = 0.0;
    }
    fraction = std::clamp(fraction, 0.0, 1.0);
    std::lock_guard lock(mutex_);
    if (fraction > fraction_) {
        fraction_ = fraction;
    }
    if (!detail.empty()) {
        detail_ = std::move(detail);
    }
}

double JobProgress::fraction() const
{
    std::lock_guard lock(mutex_);
    return fraction_;
}

std::string JobProgress::detail() const
{
    std::lock_guard lock(mutex_);
    return detail_;
}

JobRunner::JobRunner(std::size_t workerCount)
{
    const std::size_t count = std::max<std::size_t>(1, workerCount);
    workers_.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        workers_.emplace_back([this] { workLoop(); });
    }
}

JobRunner::~JobRunner()
{
    shutdown();
}

void JobRunner::shutdown()
{
    std::vector<std::shared_ptr<JobBase>> outstanding;
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        for (auto& weak : jobs_) {
            if (auto job = weak.lock()) {
                outstanding.push_back(std::move(job));
            }
        }
    }
    for (auto& job : outstanding) {
        job->cancel();
    }
    ready_.notify_all();
    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    workers_.clear();
    std::lock_guard lock(mutex_);
    tasks_.clear();
    jobs_.clear();
}

void JobRunner::workLoop()
{
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock lock(mutex_);
            ready_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
            if (tasks_.empty()) {
                if (stopping_) {
                    return;
                }
                continue;
            }
            task = std::move(tasks_.front());
            tasks_.pop_front();
        }
        try {
            task();
        } catch (...) {
            // A task reports its own failures through the job result. Anything
            // escaping here must not take the worker thread down.
        }
    }
}

} // namespace equilorien::application
