#include "Application/JobRunner.h"
#include "TestHarness.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace equilorien;
using namespace equilorien::application;

TEST(job_runner_returns_the_result_and_snapshot)
{
    JobRunner runner(1);
    auto job = runner.submit<int>(JobSnapshot{StateRevision{7}, "snapshot-7"},
                                  [](JobContext& context) -> core::Result<int> {
                                      context.progress.report(0.5, "half");
                                      context.progress.report(1.0, "done");
                                      return 42;
                                  });
    const JobResult<int> result = job->wait();
    EXPECT_TRUE(result.state == JobState::Completed);
    EXPECT_EQ(result.value.value_or(0), 42);
    EXPECT_EQ(result.snapshot.revision.value(), std::uint64_t{7});
    EXPECT_EQ(result.snapshot.description, std::string("snapshot-7"));
    EXPECT_NEAR(result.progress, 1.0, 1e-9);
}

TEST(job_runner_runs_work_off_the_submitting_thread)
{
    JobRunner runner(1);
    const std::thread::id submitting = std::this_thread::get_id();
    auto job = runner.submit<std::thread::id>(
        JobSnapshot{}, [](JobContext&) -> core::Result<std::thread::id> { return std::this_thread::get_id(); });
    const JobResult<std::thread::id> result = job->wait();
    EXPECT_TRUE(result.state == JobState::Completed);
    EXPECT_TRUE(result.value.has_value());
    EXPECT_TRUE(*result.value != submitting);
}

TEST(job_runner_cancels_cooperative_work)
{
    JobRunner runner(1);
    auto job = runner.submit<int>(JobSnapshot{}, [](JobContext& context) -> core::Result<int> {
        while (!context.cancellation.requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return 1;
    });
    job->cancel();
    const JobResult<int> result = job->wait();
    EXPECT_TRUE(result.state == JobState::Cancelled);
    EXPECT_FALSE(result.value.has_value());
}

TEST(job_runner_rejects_stale_results)
{
    JobRunner runner(1);
    auto job = runner.submit<int>(JobSnapshot{StateRevision{1}, "old"},
                                  [](JobContext&) -> core::Result<int> { return 5; });
    const JobResult<int> result = job->wait();

    int applied = 0;
    const auto stale = applyIfCurrent(result, StateRevision{2}, [&](int value) {
        applied = value;
        return core::Status{};
    });
    EXPECT_FALSE(stale.ok());
    EXPECT_TRUE(stale.error().code == core::ErrorCode::StaleResult);
    EXPECT_EQ(applied, 0);

    const auto current = applyIfCurrent(result, StateRevision{1}, [&](int value) {
        applied = value;
        return core::Status{};
    });
    EXPECT_TRUE(current.ok());
    EXPECT_EQ(applied, 5);
}

TEST(job_runner_reports_progress_monotonically)
{
    JobRunner runner(1);
    auto job = runner.submit<int>(JobSnapshot{}, [](JobContext& context) -> core::Result<int> {
        context.progress.report(0.75, "most");
        context.progress.report(0.25, "late");
        return 0;
    });
    const JobResult<int> result = job->wait();
    EXPECT_NEAR(result.progress, 0.75, 1e-9);
}

TEST(job_runner_turns_exceptions_into_errors)
{
    JobRunner runner(1);
    auto job = runner.submit<int>(JobSnapshot{}, [](JobContext&) -> core::Result<int> {
        throw std::runtime_error("boom");
    });
    const JobResult<int> result = job->wait();
    EXPECT_TRUE(result.state == JobState::Failed);
    EXPECT_TRUE(result.error.has_value());
    EXPECT_EQ(result.error->message, std::string("boom"));
}

TEST(job_runner_turns_failed_results_into_errors)
{
    JobRunner runner(1);
    auto job = runner.submit<int>(JobSnapshot{}, [](JobContext&) -> core::Result<int> {
        return core::makeError(core::ErrorCode::Infeasible, "no plan fits");
    });
    const JobResult<int> result = job->wait();
    EXPECT_TRUE(result.state == JobState::Failed);
    EXPECT_TRUE(result.error.has_value());
    EXPECT_TRUE(result.error->code == core::ErrorCode::Infeasible);
    EXPECT_EQ(result.error->message, std::string("no plan fits"));
}

TEST(job_runner_bounds_concurrent_work)
{
    JobRunner runner(2);
    EXPECT_EQ(runner.workerCount(), std::size_t{2});
    std::atomic<int> active{0};
    std::atomic<int> maximum{0};
    std::vector<std::shared_ptr<Job<int>>> jobs;
    for (int index = 0; index < 6; ++index) {
        jobs.push_back(runner.submit<int>(JobSnapshot{}, [&](JobContext&) -> core::Result<int> {
            const int now = active.fetch_add(1) + 1;
            int seen = maximum.load();
            while (seen < now && !maximum.compare_exchange_weak(seen, now)) {
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            active.fetch_sub(1);
            return 0;
        }));
    }
    for (auto& job : jobs) {
        const auto result = job->wait();
        (void)result;
    }
    EXPECT_TRUE(maximum.load() <= 2);
    EXPECT_TRUE(maximum.load() >= 1);
}

TEST(job_runner_shutdown_cancels_outstanding_work)
{
    std::shared_ptr<Job<int>> job;
    {
        JobRunner runner(1);
        job = runner.submit<int>(JobSnapshot{}, [](JobContext& context) -> core::Result<int> {
            while (!context.cancellation.requested()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            return 1;
        });
    }
    const auto result = job->tryResult();
    EXPECT_TRUE(result.has_value());
    EXPECT_TRUE(result->state == JobState::Cancelled);
}
