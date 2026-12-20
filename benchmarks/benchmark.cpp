// Reproducible workload benchmarks for the planning core (PLAN sections
// 142-143). Every tier prints the environment, the problem size, the dataset,
// the solver limits and the measurement methodology together with the result,
// so a number can never be quoted without its context.

#include "Allocation/Allocator.h"
#include "Core/Time.h"
#include "Core/Types.h"
#include "Insights/Statistics.h"
#include "Scheduling/Entities.h"
#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>

#include <psapi.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace {

using namespace equilorien;

using Clock = std::chrono::steady_clock;

struct Measurement {
    double milliseconds{0.0};
    std::optional<std::uint64_t> memoryDeltaBytes;
};

// Current resident set size. This is a process-level approximation, not an
// allocator-level count.
std::optional<std::uint64_t> residentBytes()
{
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof(counters))) {
        return static_cast<std::uint64_t>(counters.WorkingSetSize);
    }
    return std::nullopt;
#elif defined(__linux__)
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind("VmRSS:", 0) == 0) {
            return std::stoull(line.substr(6)) * 1024ULL;
        }
    }
    return std::nullopt;
#else
    return std::nullopt;
#endif
}

const char* memoryMethodology()
{
#if defined(_WIN32)
    return "working-set delta before/after each run (Windows process memory counters)";
#elif defined(__linux__)
    return "resident-set delta before/after each run (/proc/self/status VmRSS)";
#else
    return "not measured on this platform";
#endif
}

template <typename Work>
Measurement measured(Work work, int repetitions)
{
    Measurement best{1e300, std::nullopt};
    for (int i = 0; i < repetitions; ++i) {
        const auto before = residentBytes();
        const auto start = Clock::now();
        work();
        const auto stop = Clock::now();
        const auto after = residentBytes();

        const double milliseconds = std::chrono::duration<double, std::milli>(stop - start).count();
        best.milliseconds = std::min(best.milliseconds, milliseconds);
        if (before && after && *after > *before) {
            const std::uint64_t delta = *after - *before;
            best.memoryDeltaBytes = best.memoryDeltaBytes ? std::max(*best.memoryDeltaBytes, delta) : delta;
        }
    }
    return best;
}

std::string compilerName()
{
#if defined(__clang__)
    return std::string("Clang ") + __clang_version__;
#elif defined(__GNUC__)
    return "GCC " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__) + "." +
           std::to_string(__GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
    return "MSVC " + std::to_string(_MSC_VER);
#else
    return "unknown compiler";
#endif
}

std::string platformName()
{
#if defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#elif defined(__linux__)
    return "Linux";
#else
    return "unknown OS";
#endif
}

std::string architectureName()
{
#if defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#else
    return "unknown architecture";
#endif
}

std::string buildConfiguration()
{
#if defined(NDEBUG)
    return "Release";
#else
    return "Debug";
#endif
}

void printEnvironment()
{
    std::cout << "  hardware=" << architectureName() << ", " << std::thread::hardware_concurrency()
              << " logical processors\n"
              << "  os=" << platformName() << "\n"
              << "  compiler=" << compilerName() << "\n"
              << "  build=" << buildConfiguration() << "\n"
              << "  qt=none (headless benchmark target)\n";
}

std::string formatMemory(const Measurement& measurement)
{
    if (!measurement.memoryDeltaBytes) {
        return "n/a";
    }
    std::ostringstream stream;
    stream << *measurement.memoryDeltaBytes << " B";
    return stream.str();
}

void printMeasurement(const std::string& label, const Measurement& measurement)
{
    std::cout << "  " << std::left << std::setw(28) << label << " ms=" << std::fixed << std::setprecision(3)
              << measurement.milliseconds << " memory_delta=" << formatMemory(measurement) << "\n";
}

// ---------------------------------------------------------------------------
// Allocation workloads
// ---------------------------------------------------------------------------

struct AllocationWorkload {
    allocation::AllocationProblem problem;
    allocation::BenefitFunction benefit;
};

AllocationWorkload makeAllocationWorkload(int candidateCount, int budgetMinutes)
{
    AllocationWorkload workload;
    workload.problem.budget = core::Duration::fromMinutes(budgetMinutes);
    workload.problem.objectiveId = "benchmark-course-grade-improvement";

    std::map<std::string, std::vector<double>> blocks;
    for (int i = 0; i < candidateCount; ++i) {
        const std::string id = "candidate-" + std::to_string(i);
        workload.problem.candidates.push_back(
            allocation::AllocationCandidate{id, id, "benchmark", "", core::Duration{}, core::Duration::fromMinutes(120),
                                            core::Duration::fromMinutes(15), false, 1.0});

        std::vector<double> values;
        const double ceiling = 4.0 + static_cast<double>(i % 7);
        const double efficiency = 0.15 + 0.05 * static_cast<double>(i % 5);
        double previous = 0.0;
        for (int block = 0; block < 8; ++block) {
            const double t = static_cast<double>(block + 1) * 15.0;
            const double value = ceiling * (1.0 - std::exp(-efficiency * t / 60.0));
            values.push_back(std::max(0.0, value - previous));
            previous = value;
        }
        blocks[id] = values;
    }

    workload.benefit = [blocks](const allocation::AllocationCandidate& candidate, core::Duration effort) {
        const auto found = blocks.find(candidate.id);
        if (found == blocks.end()) {
            return 0.0;
        }
        const auto count = static_cast<std::size_t>(std::max(0.0, effort.minutes() / 15.0));
        double total = 0.0;
        for (std::size_t i = 0; i < count && i < found->second.size(); ++i) {
            total += found->second[i];
        }
        return total;
    };
    return workload;
}

void runAllocationTier(const std::string& tier, int candidateCount, int budgetMinutes, int repetitions)
{
    const AllocationWorkload workload = makeAllocationWorkload(candidateCount, budgetMinutes);

    allocation::AllocationResult exact;
    const Measurement exactTime =
        measured([&] { exact = allocation::solveDynamicProgram(workload.problem, workload.benefit); }, repetitions);
    allocation::AllocationResult greedy;
    const Measurement greedyTime =
        measured([&] { greedy = allocation::solveMarginal(workload.problem, workload.benefit); }, repetitions);

    std::cout << "tier=" << tier << " phase=allocation\n"
              << "  problem=candidates " << candidateCount << ", budget " << budgetMinutes
              << " min, increment 15 min, 8 blocks each\n"
              << "  limits=dynamic program maxStates 2000000, greedy marginal, repetitions " << repetitions << "\n"
              << "  methodology=best wall clock of N repetitions (steady_clock); memory is " << memoryMethodology()
              << "\n";
    printEnvironment();
    printMeasurement("allocation.dynamic-program", exactTime);
    std::cout << "    status=" << core::toString(exact.status) << " objective=" << exact.objectiveValue << "\n";
    printMeasurement("allocation.marginal", greedyTime);
    std::cout << "    status=" << core::toString(greedy.status) << " objective=" << greedy.objectiveValue << "\n";
}

// ---------------------------------------------------------------------------
// Scheduling workloads
// ---------------------------------------------------------------------------

struct SchedulingTier {
    std::string name;
    std::string dataset;
    int activities{0};
    int participants{0};
    int horizonDays{0};
    int effortMinutes{60};
    int repetitions{1};
};

scheduling::SchedulingInput makeSchedulingInput(const SchedulingTier& tier)
{
    const core::Instant start(std::chrono::seconds(1'800'000'000));
    const core::Instant end = start + std::chrono::hours(24 * tier.horizonDays);

    scheduling::SchedulingInput input;
    input.horizon = core::Interval{start, end};
    input.availabilityWindows = {core::Interval{start, end}};
    input.minimumWindowLength = core::Duration::fromMinutes(15);

    std::vector<std::string> participantIds;
    for (int p = 0; p < tier.participants; ++p) {
        participantIds.push_back("participant-" + std::to_string(p));
    }

    // A recurring morning commitment for every participant.
    for (int day = 0; day < tier.horizonDays; ++day) {
        const core::Instant dayStart = start + std::chrono::hours(24 * day);
        for (int p = 0; p < tier.participants; ++p) {
            scheduling::FixedEvent event;
            event.id = "commitment-" + std::to_string(day) + "-" + std::to_string(p);
            event.title = "Morning commitment";
            event.interval = core::Interval{dayStart + std::chrono::hours(9),
                                            dayStart + std::chrono::hours(10) + std::chrono::minutes(30)};
            event.participantIds = {participantIds[static_cast<std::size_t>(p)]};
            input.fixedEvents.push_back(std::move(event));
        }
    }

    for (int i = 0; i < tier.activities; ++i) {
        scheduling::Activity activity;
        activity.id = "activity-" + std::to_string(i);
        activity.responsibilityId = activity.id;
        activity.title = activity.id;
        activity.remainingEffort = core::Duration::fromMinutes(tier.effortMinutes + (i % 3) * 15);
        activity.minSessionLength = core::Duration::fromMinutes(15);
        activity.participantIds = {participantIds[static_cast<std::size_t>(i) % participantIds.size()]};
        input.activities.push_back(std::move(activity));
    }
    return input;
}

void runSchedulingTier(const SchedulingTier& tier)
{
    const scheduling::SchedulingInput input = makeSchedulingInput(tier);

    core::Result<scheduling::Plan> scheduled = core::makeError(core::ErrorCode::Internal, "not run");
    const Measurement buildTime = measured([&] { scheduled = scheduling::buildSchedule(input); }, tier.repetitions);
    if (!scheduled) {
        std::cout << "tier=" << tier.name << " phase=scheduling error=" << scheduled.error().describe() << "\n";
        return;
    }
    scheduling::ValidationReport report;
    const Measurement validateTime =
        measured([&] { report = scheduling::validatePlan(input, scheduled.value()); }, tier.repetitions);

    std::cout << "tier=" << tier.name << " phase=scheduling\n"
              << "  dataset=" << tier.dataset << "\n"
              << "  problem=activities " << tier.activities << ", participants " << tier.participants
              << ", fixed events " << input.fixedEvents.size() << ", horizon " << tier.horizonDays << " day(s)\n"
              << "  limits=greedy constructive scheduler, session minimum 15 min, repetitions " << tier.repetitions
              << "\n"
              << "  methodology=best wall clock of N repetitions (steady_clock); memory is " << memoryMethodology()
              << "\n";
    printEnvironment();
    printMeasurement("scheduling.build", buildTime);
    std::cout << "    sessions=" << scheduled.value().sessions.size()
              << " unallocated=" << scheduled.value().unallocated.size()
              << " status=" << core::toString(scheduled.value().status) << "\n";
    printMeasurement("scheduling.validate", validateTime);
    std::cout << "    issues=" << report.issues.size() << " errors=" << report.count(scheduling::IssueSeverity::Error)
              << "\n";
}

// ---------------------------------------------------------------------------
// Historical stress
// ---------------------------------------------------------------------------

void runHistoricalStress(int sampleCount, int repetitions)
{
    std::vector<double> values(static_cast<std::size_t>(sampleCount));
    std::vector<double> weights(static_cast<std::size_t>(sampleCount));
    for (int i = 0; i < sampleCount; ++i) {
        values[static_cast<std::size_t>(i)] =
            50.0 + 20.0 * std::sin(static_cast<double>(i) * 0.1) + static_cast<double>(i % 17) - 8.0;
        weights[static_cast<std::size_t>(i)] = 1.0 + static_cast<double>(i % 5);
    }

    double sink = 0.0;
    const Measurement time = measured(
        [&] {
            sink += insights::statistics::mean(values);
            sink += insights::statistics::median(values);
            sink += insights::statistics::quantile(values, 0.9);
            sink += insights::statistics::medianAbsoluteDeviation(values);
            sink += insights::statistics::interquartileRange(values);
            sink += insights::statistics::weightedMedian(values, weights);
            const auto correlation = insights::statistics::pearsonCorrelation(values, weights);
            sink += correlation.value_or(0.0);
        },
        repetitions);

    std::cout << "tier=historical-stress phase=statistics\n"
              << "  dataset=" << sampleCount
              << " synthetic historical observations (score distribution plus recency weights)\n"
              << "  problem=mean, median, p90, MAD, IQR, weighted median, correlation\n"
              << "  limits=repetitions " << repetitions << "\n"
              << "  methodology=best wall clock of N repetitions (steady_clock); memory is " << memoryMethodology()
              << "\n";
    printEnvironment();
    printMeasurement("statistics.descriptive", time);
    std::cout << "    checksum=" << sink << " (printed so the work cannot be optimized away)\n";
}

} // namespace

int main()
{
    std::cout << "Equilorien benchmarks\n"
              << "Every block states hardware, OS, compiler, build, problem size, dataset, limits and\n"
              << "methodology. Times are best-of-N wall clock measurements, not promises.\n\n";

    runAllocationTier("personal-day", 20, 8 * 60, 20);
    runAllocationTier("busy-student-week", 75, 7 * 4 * 60, 5);
    runAllocationTier("academic-term", 200, 90 * 4 * 60, 1);
    runAllocationTier("complex-month", 100, 30 * 4 * 60, 2);

    runSchedulingTier(SchedulingTier{"personal-day", "20 responsibilities, 1 participant, 1 day", 20, 1, 1, 45, 20});
    runSchedulingTier(
        SchedulingTier{"busy-student-week", "75 responsibilities, 2 participants, 7 days", 75, 2, 7, 45, 5});
    runSchedulingTier(
        SchedulingTier{"complex-month", "400 responsibilities, 5 participants, 30 days", 400, 5, 30, 60, 1});
    runSchedulingTier(SchedulingTier{"organization", "60 responsibilities, 30 participants, 7 days", 60, 30, 7, 60, 1});
    runSchedulingTier(
        SchedulingTier{"large-coordination", "40 responsibilities, 100 participants, 14 days", 40, 100, 14, 60, 1});

    runHistoricalStress(20000, 3);
    return 0;
}
