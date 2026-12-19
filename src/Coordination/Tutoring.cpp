#include "Coordination/Tutoring.h"

#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>

namespace equilorien::coordination {

namespace {

bool hasSubject(const TutorProfile& tutor, const std::string& subject)
{
    return std::find(tutor.subjects.begin(), tutor.subjects.end(), subject) != tutor.subjects.end();
}

double statePreference(AvailabilityState state)
{
    switch (state) {
    case AvailabilityState::Preferred: return 2.0;
    case AvailabilityState::Available: return 1.0;
    case AvailabilityState::Inconvenient: return -1.0;
    default: return 0.0;
    }
}

int cancellationsFor(const TutoringHistory& history, const ParticipantId& tutor, const ParticipantId& student)
{
    const auto it = history.cancellationsByPair.find({tutor, student});
    return it == history.cancellationsByPair.end() ? 0 : it->second;
}

int loadFor(const std::map<ParticipantId, int>& loads, const ParticipantId& tutor)
{
    const auto it = loads.find(tutor);
    return it == loads.end() ? 0 : it->second;
}

std::vector<Duration> durationOptions(Duration preferred, Duration minimum, std::chrono::minutes step)
{
    std::vector<Duration> options;
    const std::int64_t stepSeconds = std::chrono::duration_cast<std::chrono::seconds>(step).count();
    Duration current = preferred < minimum ? minimum : preferred;
    while (true) {
        options.push_back(current);
        if (current.seconds() <= minimum.seconds() || stepSeconds <= 0) {
            break;
        }
        const std::int64_t next = current.seconds() - stepSeconds;
        if (next < minimum.seconds()) {
            break;
        }
        current = Duration::fromSeconds(next);
    }
    if (options.empty()) {
        options.push_back(minimum);
    }
    return options;
}

std::vector<Interval> searchWindows(const StudentRequest& student, const Interval& planningWindow)
{
    if (student.preferredWindows.empty()) {
        return {planningWindow};
    }
    std::vector<Interval> windows;
    for (const auto& preferred : student.preferredWindows) {
        if (const auto overlap = preferred.intersection(planningWindow)) {
            windows.push_back(*overlap);
        }
    }
    return windows;
}

struct Candidate {
    ParticipantId tutor;
    ParticipantId student;
    std::string subject;
    Interval interval;
    Duration duration;
    double score{0.0};
    std::vector<std::string> reasons;
};

std::string joinReasons(const std::vector<std::string>& reasons)
{
    std::string text;
    for (std::size_t i = 0; i < reasons.size(); ++i) {
        if (i != 0) {
            text += "; ";
        }
        text += reasons[i];
    }
    return text;
}

} // namespace

TutoringPlan allocateTutoring(const TutoringRequest& request, const CoordinationWorld& world,
                              const TutoringHistory& history, const TimeZoneConverter& converter)
{
    TutoringPlan plan;
    if (!isValidInterval(request.planningWindow)) {
        plan.status = core::SolverStatus::InvalidInput;
        plan.unassignedExplanations.push_back("The planning window must have a positive length.");
        return plan;
    }

    std::map<ParticipantId, int> loads = history.sessionsAssignedByTutor;
    std::map<ParticipantId, std::vector<Candidate>> candidatesByStudent;
    std::map<ParticipantId, std::vector<std::string>> problemsByStudent;

    for (const auto& student : request.students) {
        bool competentTutorExists = false;
        bool capacityExists = false;
        bool mutualSlotExists = false;

        for (const auto& tutor : request.tutors) {
            if (!hasSubject(tutor, student.subject)) {
                continue;
            }
            competentTutorExists = true;
            if (loadFor(loads, tutor.id) >= tutor.maxWeeklySessions) {
                problemsByStudent[student.id].push_back(
                    "tutor " + tutor.id.value() + " is at the weekly workload limit");
                continue;
            }
            capacityExists = true;

            std::optional<Candidate> best;
            int feasibleStarts = 0;
            const auto durations = durationOptions(student.preferredDuration, student.minimumDuration,
                                                  request.granularity);
            for (const auto& window : searchWindows(student, request.planningWindow)) {
                for (const Instant& start : gridStarts(window, student.minimumDuration, request.granularity)) {
                    bool startFeasible = false;
                    for (const auto& duration : durations) {
                        const Interval interval(start, start + std::chrono::seconds(duration.seconds()));
                        if (!covers(window, interval)) {
                            continue;
                        }
                        const AvailabilityState tutorState = world.availabilityOf(tutor.id, interval, converter);
                        const AvailabilityState studentState = world.availabilityOf(student.id, interval, converter);
                        if (!isSchedulingUsable(tutorState) || !isSchedulingUsable(studentState)) {
                            continue;
                        }
                        if (!startFeasible) {
                            ++feasibleStarts;
                            startFeasible = true;
                        }

                        const int load = loadFor(loads, tutor.id);
                        const int cancellations = cancellationsFor(history, tutor.id, student.id);
                        double score = 100.0 + statePreference(tutorState) + statePreference(studentState);
                        score -= 8.0 * static_cast<double>(load);
                        score -= 5.0 * static_cast<double>(cancellations);
                        if (duration == student.preferredDuration) {
                            score += 2.0;
                        }

                        Candidate candidate;
                        candidate.tutor = tutor.id;
                        candidate.student = student.id;
                        candidate.subject = student.subject;
                        candidate.interval = interval;
                        candidate.duration = duration;
                        candidate.score = score;
                        candidate.reasons.push_back("subject '" + student.subject + "' matches tutor skill");
                        candidate.reasons.push_back("both available: tutor " + std::string(toString(tutorState))
                                                    + ", student " + toString(studentState));
                        const auto previous = history.previousTutorByStudent.find(student.id);
                        if (previous != history.previousTutorByStudent.end() && previous->second == tutor.id) {
                            score += 15.0;
                            candidate.score = score;
                            candidate.reasons.push_back("continues with the previous tutor");
                        }
                        candidate.reasons.push_back("tutor workload after assignment: "
                                                    + std::to_string(load + 1) + "/"
                                                    + std::to_string(tutor.maxWeeklySessions));
                        if (cancellations > 0) {
                            candidate.reasons.push_back(std::to_string(cancellations)
                                                        + " earlier cancellation(s) for this pair");
                        }
                        if (duration < student.preferredDuration) {
                            candidate.reasons.push_back(
                                "shorter than preferred by "
                                + std::to_string(static_cast<int>(student.preferredDuration.minutes()
                                                                  - duration.minutes()))
                                + " minutes");
                        }
                        if (!best || candidate.score > best->score) {
                            best = std::move(candidate);
                        }
                        break; // longest feasible duration at this start
                    }
                }
            }

            if (best) {
                mutualSlotExists = true;
                if (feasibleStarts == 1) {
                    best->reasons.push_back("only one mutually available slot for this tutor");
                }
                candidatesByStudent[student.id].push_back(std::move(*best));
            }
        }

        if (!competentTutorExists) {
            problemsByStudent[student.id].push_back("no tutor teaches '" + student.subject + "'");
        } else if (!capacityExists) {
            problemsByStudent[student.id].push_back("all competent tutors are at their workload limit");
        } else if (!mutualSlotExists) {
            problemsByStudent[student.id].push_back("no mutual availability in the requested windows");
        }
    }

    std::vector<Candidate> flat;
    for (auto& [student, candidates] : candidatesByStudent) {
        (void)student;
        for (auto& candidate : candidates) {
            flat.push_back(candidate);
        }
    }
    std::sort(flat.begin(), flat.end(), [](const Candidate& left, const Candidate& right) {
        if (left.score != right.score) {
            return left.score > right.score;
        }
        if (left.tutor != right.tutor) {
            return left.tutor < right.tutor;
        }
        return left.interval.begin() < right.interval.begin();
    });

    std::set<ParticipantId> assignedStudents;
    for (const auto& candidate : flat) {
        if (assignedStudents.count(candidate.student) != 0) {
            continue;
        }
        const TutorProfile* tutor = nullptr;
        for (const auto& profile : request.tutors) {
            if (profile.id == candidate.tutor) {
                tutor = &profile;
                break;
            }
        }
        if (tutor == nullptr || loadFor(loads, candidate.tutor) >= tutor->maxWeeklySessions) {
            continue;
        }
        TutoringAssignment assignment;
        assignment.tutor = candidate.tutor;
        assignment.student = candidate.student;
        assignment.subject = candidate.subject;
        assignment.interval = candidate.interval;
        assignment.duration = candidate.duration;
        assignment.score = candidate.score;
        assignment.reasons = candidate.reasons;

        for (const auto& other : candidatesByStudent[candidate.student]) {
            if (other.tutor == candidate.tutor && other.interval.begin() == candidate.interval.begin()) {
                continue;
            }
            TutoringAssignment alternative;
            alternative.tutor = other.tutor;
            alternative.student = other.student;
            alternative.subject = other.subject;
            alternative.interval = other.interval;
            alternative.duration = other.duration;
            alternative.score = other.score;
            alternative.reasons = other.reasons;
            assignment.alternatives.push_back(std::move(alternative));
            if (assignment.alternatives.size() >= 3) {
                break;
            }
        }

        loads[candidate.tutor] = loadFor(loads, candidate.tutor) + 1;
        assignedStudents.insert(candidate.student);
        plan.assignments.push_back(std::move(assignment));
    }

    for (const auto& student : request.students) {
        if (assignedStudents.count(student.id) != 0) {
            continue;
        }
        auto& problems = problemsByStudent[student.id];
        if (!candidatesByStudent[student.id].empty()) {
            problems.push_back("all feasible tutors reached their workload limit");
        }
        if (problems.empty()) {
            problems.push_back("no feasible tutor was found");
        }
        plan.unassignedExplanations.push_back("student " + student.id.value() + ": " + joinReasons(problems));
    }

    plan.status = plan.assignments.empty() ? core::SolverStatus::NoFeasibleWithinLimit
                                           : core::SolverStatus::FeasibleHeuristic;
    return plan;
}

TutoringReschedulePlan rescheduleTutoringSession(const TutoringAssignment& canceled, const CoordinationWorld& world,
                                                 Interval window, const TutoringHistory& history,
                                                 const TimeZoneConverter& converter, Duration minimumDuration,
                                                 std::chrono::minutes granularity)
{
    TutoringReschedulePlan plan;
    if (!isValidInterval(window)) {
        plan.status = core::SolverStatus::InvalidInput;
        plan.explanation = "The reschedule window must have a positive length.";
        return plan;
    }

    const int cancellations = cancellationsFor(history, canceled.tutor, canceled.student);
    const auto durations = durationOptions(canceled.duration, minimumDuration, granularity);
    for (const auto& duration : durations) {
        for (const Instant& start : gridStarts(window, duration, granularity)) {
            const Interval interval(start, start + std::chrono::seconds(duration.seconds()));
            if (!covers(window, interval)) {
                continue;
            }
            if (!isSchedulingUsable(world.availabilityOf(canceled.tutor, interval, converter))
                || !isSchedulingUsable(world.availabilityOf(canceled.student, interval, converter))) {
                continue;
            }
            TutoringAssignment option = canceled;
            option.interval = interval;
            option.duration = duration;
            option.alternatives.clear();
            option.reasons.clear();
            option.reasons.push_back(duration == canceled.duration
                                         ? "full session rescheduled"
                                         : "shorter session by "
                                               + std::to_string(static_cast<int>(canceled.duration.minutes()
                                                                                 - duration.minutes()))
                                               + " minutes");
            option.reasons.push_back("both tutor and student available");
            if (cancellations > 0) {
                option.reasons.push_back(std::to_string(cancellations)
                                         + " earlier cancellation(s) for this pair; a fixed recurring slot may help");
            }
            plan.options.push_back(std::move(option));
            break; // earliest slot for this duration
        }
        if (plan.options.size() >= 5) {
            break;
        }
    }

    if (plan.options.empty()) {
        plan.status = core::SolverStatus::NoFeasibleWithinLimit;
        plan.explanation = "No slot for this tutor and student in the new window, even at the minimum duration.";
        return plan;
    }
    plan.status = core::SolverStatus::FeasibleHeuristic;
    plan.explanation = "Found " + std::to_string(plan.options.size()) + " reschedule option(s); the first keeps the "
                       + std::string(plan.options.front().duration == canceled.duration ? "full duration."
                                                                                       : "session shorter.");
    return plan;
}

} // namespace equilorien::coordination
