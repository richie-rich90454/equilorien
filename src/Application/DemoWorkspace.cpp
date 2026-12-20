#include "Application/DemoWorkspace.h"

#include "Application/Workspace.h"
#include "Persistence/Records.h"
#include "Responsibilities/Responsibility.h"

#include <chrono>
#include <string>

namespace equilorien::application {

namespace {

core::Instant nowInstant()
{
    return core::Instant(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()));
}

core::Result<int> failure(const core::Error& error, const char* step)
{
    return core::Error{error.code, error.message, std::string("demonstration workspace: ") + step};
}

} // namespace

core::Result<int> populateDemonstrationWorkspace(Workspace& workspace)
{
    if (workspace.readOnly()) {
        return core::Error{core::ErrorCode::Conflict, "the workspace is open read-only",
                           "demonstration workspace"};
    }

    const core::Instant now = nowInstant();
    int written = 0;

    persistence::CourseRecord mathematics;
    mathematics.code = "MATH-201";
    mathematics.title = "Linear Algebra";
    mathematics.credits = 5.0;
    const auto storedMathematics = workspace.addCourse(mathematics);
    if (!storedMathematics) {
        return failure(storedMathematics.error(), "course");
    }
    ++written;

    persistence::CourseRecord chemistry;
    chemistry.code = "CHEM-101";
    chemistry.title = "General Chemistry";
    chemistry.credits = 4.0;
    const auto storedChemistry = workspace.addCourse(chemistry);
    if (!storedChemistry) {
        return failure(storedChemistry.error(), "course");
    }
    ++written;

    persistence::AssessmentRecord midterm;
    midterm.courseId = storedMathematics.value().id;
    midterm.title = "Linear algebra midterm";
    midterm.kind = "exam";
    midterm.category = "Exams";
    midterm.dueAt = now + std::chrono::hours(24 * 3);
    midterm.maxPoints = 100.0;
    midterm.weight = 30.0;
    midterm.preparationMinutes = 180;
    const auto storedMidterm = workspace.addAssessment(midterm);
    if (!storedMidterm) {
        return failure(storedMidterm.error(), "assessment");
    }
    ++written;

    persistence::AssessmentRecord labReport;
    labReport.courseId = storedChemistry.value().id;
    labReport.title = "Titration lab report";
    labReport.kind = "essay";
    labReport.category = "Labs";
    labReport.dueAt = now + std::chrono::hours(24 * 6);
    labReport.maxPoints = 50.0;
    labReport.weight = 15.0;
    const auto storedLab = workspace.addAssessment(labReport);
    if (!storedLab) {
        return failure(storedLab.error(), "assessment");
    }
    ++written;

    responsibilities::Responsibility study;
    study.title = "Prepare for the linear algebra midterm";
    study.typeId = "academic.major-assessment";
    study.categoryId = "study";
    study.status = responsibilities::LifecycleState::Active;
    study.deadlineType = responsibilities::DeadlineType::Hard;
    study.deadline = now + std::chrono::hours(24 * 3);
    study.notes = "Work through the problem sets and the summary sheet.";
    const auto storedStudy = workspace.addResponsibility(study);
    if (!storedStudy) {
        return failure(storedStudy.error(), "responsibility");
    }
    ++written;

    responsibilities::Responsibility research;
    research.title = "Finish the research summary";
    research.typeId = "research.essay";
    research.categoryId = "research";
    research.status = responsibilities::LifecycleState::InProgress;
    research.deadlineType = responsibilities::DeadlineType::Flexible;
    research.deadline = now + std::chrono::hours(24 * 7);
    const auto storedResearch = workspace.addResponsibility(research);
    if (!storedResearch) {
        return failure(storedResearch.error(), "responsibility");
    }
    ++written;

    responsibilities::Responsibility review;
    review.title = "Weekly review";
    review.typeId = "personal.routine";
    review.categoryId = "personal";
    review.status = responsibilities::LifecycleState::Planned;
    review.deadlineType = responsibilities::DeadlineType::None;
    const auto storedReview = workspace.addResponsibility(review);
    if (!storedReview) {
        return failure(storedReview.error(), "responsibility");
    }
    ++written;

    persistence::CalendarEventRecord lecture;
    lecture.title = "Linear algebra lecture";
    lecture.startsAt = now + std::chrono::hours(24);
    lecture.endsAt = lecture.startsAt + std::chrono::minutes(90);
    lecture.location = "Room 2.14";
    const auto storedLecture = workspace.addEvent(lecture);
    if (!storedLecture) {
        return failure(storedLecture.error(), "calendar event");
    }
    ++written;

    persistence::CalendarEventRecord studyGroup;
    studyGroup.title = "Study group";
    studyGroup.startsAt = now + std::chrono::hours(24 * 2);
    studyGroup.endsAt = studyGroup.startsAt + std::chrono::minutes(120);
    const auto storedGroup = workspace.addEvent(studyGroup);
    if (!storedGroup) {
        return failure(storedGroup.error(), "calendar event");
    }
    ++written;

    persistence::PlannedSessionRecord session;
    session.responsibilityId = storedStudy.value().id.value();
    session.startsAt = now + std::chrono::hours(4);
    session.endsAt = session.startsAt + std::chrono::minutes(90);
    session.plannedMinutes = 90;
    const auto storedSession = workspace.addPlannedSession(session);
    if (!storedSession) {
        return failure(storedSession.error(), "planned session");
    }
    ++written;

    const auto participant = workspace.addParticipant("Study group", "UTC");
    if (!participant) {
        return failure(participant.error(), "participant");
    }
    ++written;
    persistence::ParticipantAvailabilityRecord availability;
    availability.participantId = participant.value().id;
    availability.startsAt = now + std::chrono::hours(24 * 2);
    availability.endsAt = availability.startsAt + std::chrono::hours(2);
    availability.status = "available";
    const auto storedAvailability = workspace.addAvailability(availability);
    if (!storedAvailability) {
        return failure(storedAvailability.error(), "availability");
    }
    ++written;

    const auto scenario = workspace.createScenario("Lighter week");
    if (!scenario) {
        return failure(scenario.error(), "scenario");
    }
    ++written;

    Workspace::ReminderRecord reminder;
    reminder.responsibilityId = storedStudy.value().id.value();
    reminder.remindAt = now + std::chrono::hours(2);
    const auto storedReminder = workspace.addReminder(reminder);
    if (!storedReminder) {
        return failure(storedReminder.error(), "reminder");
    }
    ++written;

    const auto preference = workspace.setPreference("demo/generated", "1");
    if (!preference) {
        return failure(preference.error(), "preference");
    }
    ++written;

    return written;
}

} // namespace equilorien::application
