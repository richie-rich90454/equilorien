#pragma once

// Shared building blocks for the corpus scenarios: deterministic clock
// helpers, grading fixtures, allocation fixtures, coordination fixtures and a
// scratch directory. Nothing here changes module behaviour; it only assembles
// realistic inputs.

#include "Academics/Entities.h"
#include "Academics/Grading.h"
#include "Allocation/Types.h"
#include "Coordination/Availability.h"
#include "Coordination/Ids.h"
#include "Coordination/Participant.h"
#include "Coordination/World.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace equilorien::corpus {

// --- deterministic clock ----------------------------------------------------

inline core::Instant utc(int year, int month, int day, int hour = 0, int minute = 0)
{
    const core::LocalDate date{year, month, day};
    return core::Instant(std::chrono::seconds(date.toEpochDays() * 86400 + hour * 3600 + minute * 60));
}

inline core::Interval span(int year, int month, int day, int hour, int minute, int durationMinutes)
{
    const core::Instant begin = utc(year, month, day, hour, minute);
    return core::Interval(begin, begin + std::chrono::minutes(durationMinutes));
}

inline core::Interval span(core::Instant begin, core::Instant end)
{
    return core::Interval(begin, end);
}

inline core::FixedOffsetZoneConverter utcZone()
{
    return core::FixedOffsetZoneConverter();
}

// --- grading fixtures -------------------------------------------------------

inline academics::GradeEntry graded(std::string id, double score, double maxScore,
                                    std::vector<std::string> path = {})
{
    academics::GradeEntry entry;
    entry.assessmentId = academics::AssessmentId(std::move(id));
    entry.title = entry.assessmentId.value();
    entry.score = score;
    entry.maxScore = maxScore;
    entry.status = academics::ScoreStatus::Graded;
    entry.categoryPath = std::move(path);
    return entry;
}

inline academics::GradeEntry pending(std::string id, double maxScore, std::vector<std::string> path = {})
{
    academics::GradeEntry entry;
    entry.assessmentId = academics::AssessmentId(std::move(id));
    entry.title = entry.assessmentId.value();
    entry.maxScore = maxScore;
    entry.status = academics::ScoreStatus::Ungraded;
    entry.categoryPath = std::move(path);
    return entry;
}

inline academics::CategoryNode category(std::string name, double weight,
                                        std::vector<academics::CategoryNode> children = {})
{
    academics::CategoryNode node;
    node.name = std::move(name);
    node.weight = core::Weight(weight);
    node.children = std::move(children);
    return node;
}

inline academics::CourseGradebook book(academics::GradingPolicy policy,
                                       std::vector<academics::GradeEntry> entries)
{
    academics::CourseGradebook gradebook;
    gradebook.courseId = academics::CourseId("corpus-course");
    gradebook.policy = std::move(policy);
    gradebook.entries = std::move(entries);
    return gradebook;
}

inline double percentOf(const std::optional<double>& value)
{
    return value.value_or(-1.0);
}

inline double currentPercent(const academics::GradeEvaluation& evaluation)
{
    return evaluation.current.percentOr(-1.0);
}

// --- allocation fixtures ----------------------------------------------------

inline allocation::AllocationCandidate makeCandidate(const std::string& id, int blocks,
                                                     int incrementMinutes = 15, int minimum = 0)
{
    return allocation::AllocationCandidate{
        id,
        id,
        "academic",
        "",
        core::Duration::fromMinutes(minimum),
        core::Duration::fromMinutes(blocks * incrementMinutes),
        core::Duration::fromMinutes(incrementMinutes),
        minimum > 0,
        1.0};
}

inline allocation::BenefitFunction tableBenefit(const std::map<std::string, std::vector<double>>& blocks,
                                                double minutesPerBlock = 15.0)
{
    return [blocks, minutesPerBlock](const allocation::AllocationCandidate& candidate, core::Duration effort) {
        const auto found = blocks.find(candidate.id);
        if (found == blocks.end()) {
            return 0.0;
        }
        const auto count = static_cast<std::size_t>(std::max(0.0, effort.minutes() / minutesPerBlock));
        double total = 0.0;
        for (std::size_t i = 0; i < count && i < found->second.size(); ++i) {
            total += found->second[i];
        }
        return total;
    };
}

inline double allocatedMinutes(const allocation::AllocationResult& result, const std::string& id)
{
    for (const allocation::AllocationEntry& entry : result.entries) {
        if (entry.candidateId == id) {
            return entry.allocated.minutes();
        }
    }
    return -1.0;
}

// --- coordination fixtures --------------------------------------------------

inline coordination::Participant makeParticipant(std::string id, std::string name,
                                                 std::string timeZone = "UTC")
{
    coordination::Participant participant;
    participant.id = coordination::participantId(std::move(id));
    participant.displayName = std::move(name);
    participant.timeZoneId = std::move(timeZone);
    return participant;
}

inline coordination::AvailabilityEntry availabilityEntry(core::Interval interval,
                                                         coordination::AvailabilityState state,
                                                         std::string note = {})
{
    return coordination::AvailabilityEntry{interval, state, std::move(note), false};
}

inline coordination::AvailabilitySubmission submission(std::string id,
                                                       coordination::ParticipantId participant,
                                                       std::vector<coordination::AvailabilityEntry> entries,
                                                       std::string timeZone = "UTC")
{
    coordination::AvailabilitySubmission result;
    result.id = std::move(id);
    result.participant = std::move(participant);
    result.entries = std::move(entries);
    result.confirmed = true;
    result.timeZoneId = std::move(timeZone);
    if (!result.entries.empty()) {
        result.rangeBegin = core::LocalDate::fromEpochDays(
            result.entries.front().interval.begin().time_since_epoch().count() / 86400);
        result.rangeEnd = core::LocalDate::fromEpochDays(
            result.entries.back().interval.end().time_since_epoch().count() / 86400);
    }
    return result;
}

inline void addParticipant(coordination::CoordinationWorld& world, coordination::Participant participant)
{
    world.participants.push_back(std::move(participant));
}

inline void addSubmission(coordination::CoordinationWorld& world,
                          coordination::AvailabilitySubmission value)
{
    world.submissions.push_back(std::move(value));
}

inline void markAvailable(coordination::CoordinationWorld& world,
                          const coordination::ParticipantId& id, core::Interval interval)
{
    addSubmission(world, submission(id.value() + "-availability", id,
                                    {availabilityEntry(interval, coordination::AvailabilityState::Available)}));
}

inline void markState(coordination::CoordinationWorld& world, const coordination::ParticipantId& id,
                      core::Interval interval, coordination::AvailabilityState state)
{
    addSubmission(world, submission(id.value() + "-availability", id,
                                    {availabilityEntry(interval, state)}));
}

// --- scratch directory ------------------------------------------------------

// Unique directory under the current working directory, removed on
// destruction. Corpus scenarios never touch user data.
class TempDir {
public:
    TempDir()
    {
        static std::atomic<unsigned> counter{0};
        std::random_device device;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::current_path() / "corpus-test-tmp"
            / ("case-" + std::to_string(stamp) + "-" + std::to_string(device()) + "-"
               + std::to_string(counter++));
        std::filesystem::create_directories(path_);
    }

    ~TempDir()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

    [[nodiscard]] std::string file(const std::string& name) const
    {
        return (path_ / name).string();
    }

private:
    std::filesystem::path path_;
};

} // namespace equilorien::corpus
