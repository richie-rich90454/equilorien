#include "demo_datasets.h"

#include <QDateTime>
#include <QJsonArray>
#include <QTime>

#include <chrono>
#include <climits>
#include <memory>
#include <string>
#include <vector>

#include "Application/Workspace.h"
#include "Core/Time.h"
#include "Persistence/Connection.h"
#include "Persistence/Records.h"
#include "Persistence/Repositories.h"
#include "core/ApplicationWorkspaceFacade.h"

namespace equilorien::demo {
namespace {

using equilorien::application::Workspace;
using equilorien::desktop::ApplicationWorkspaceFacade;

core::Instant at(const QDate &date, const QTime &time = QTime(9, 0))
{
    return core::Instant(std::chrono::seconds(QDateTime(date, time).toSecsSinceEpoch()));
}

struct Ctx {
    ApplicationWorkspaceFacade &facade;
    Workspace &workspace;
    QDate anchor;
    QJsonObject summary{
        {QStringLiteral("responsibilities"), 0},
        {QStringLiteral("courses"), 0},
        {QStringLiteral("assessments"), 0},
        {QStringLiteral("grades"), 0},
        {QStringLiteral("events"), 0},
        {QStringLiteral("plannedSessions"), 0},
        {QStringLiteral("participants"), 0},
        {QStringLiteral("scenarios"), 0},
        {QStringLiteral("resources"), 0},
    };
    QString error;

    QDate day(int offset) const { return anchor.addDays(offset); }

    bool fail(const QString &message)
    {
        error = message;
        return false;
    }

    bool facadeDone(const QString &result, const char *what)
    {
        if (result.isEmpty()) {
            return true;
        }
        return fail(QStringLiteral("%1 failed: %2").arg(QLatin1String(what), result));
    }

    void count(const char *key)
    {
        summary[key] = summary.value(QLatin1String(key)).toInt() + 1;
    }

    QString responsibility(const QString &title, const QString &category, const QString &status,
                           int dueOffset, const QString &notes, int importance, int urgency,
                           int minutes)
    {
        const QString errorText = facade.createResponsibility(
            title, category, status, dueOffset == INT_MIN ? QDate() : day(dueOffset), notes,
            importance, urgency, minutes);
        if (!errorText.isEmpty()) {
            error = QStringLiteral("createResponsibility(%1): %2").arg(title, errorText);
            return QString();
        }
        count("responsibilities");
        for (const auto &item : facade.responsibilities()) {
            if (item.title == title) {
                return item.id;
            }
        }
        error = QStringLiteral("created responsibility %1 was not listed").arg(title);
        return QString();
    }

    QString course(const QString &code, const QString &title, double credits)
    {
        persistence::CourseRecord record;
        record.code = code.toStdString();
        record.title = title.toStdString();
        record.credits = credits;
        const auto stored = workspace.addCourse(record);
        if (!stored) {
            error = QStringLiteral("addCourse(%1) failed").arg(code);
            return QString();
        }
        count("courses");
        return QString::fromStdString(stored.value().id);
    }

    QString assessment(const QString &courseId, const QString &title, const QString &kind,
                       const QString &category, int dueOffset, double maxPoints, double weight,
                       int preparationMinutes, const QString &status = QStringLiteral("planned"),
                       double preparedness = -1.0)
    {
        persistence::AssessmentRecord record;
        record.courseId = courseId.toStdString();
        record.title = title.toStdString();
        record.kind = kind.toStdString();
        record.category = category.toStdString();
        record.dueAt = at(day(dueOffset), QTime(9, 0));
        record.maxPoints = maxPoints;
        record.weight = weight;
        record.preparationMinutes = preparationMinutes;
        record.status = status.toStdString();
        if (preparedness >= 0.0) {
            record.preparedness = preparedness;
        }
        const auto stored = workspace.addAssessment(record);
        if (!stored) {
            error = QStringLiteral("addAssessment(%1) failed").arg(title);
            return QString();
        }
        count("assessments");
        return QString::fromStdString(stored.value().id);
    }

    bool grade(const QString &courseId, double earned, double possible)
    {
        persistence::GradeRecordRecord record;
        record.courseId = courseId.toStdString();
        record.pointsEarned = earned;
        record.pointsPossible = possible;
        record.percentage = possible > 0.0 ? earned / possible * 100.0 : 0.0;
        record.recordedAt = at(day(-7));
        const auto stored = workspace.addGradeRecord(record);
        if (!stored) {
            return fail(QStringLiteral("addGradeRecord failed"));
        }
        count("grades");
        return true;
    }

    QString event(const QString &title, int dayOffset, const QTime &start, int minutes)
    {
        const QString errorText = facade.createEvent(title, day(dayOffset), start, minutes);
        if (!errorText.isEmpty()) {
            return QString();
        }
        count("events");
        return title;
    }

    bool plannedSession(const QString &responsibilityId, int dayOffset, const QTime &start, int minutes)
    {
        persistence::PlannedSessionRecord record;
        record.responsibilityId = responsibilityId.toStdString();
        record.startsAt = at(day(dayOffset), start);
        record.endsAt = at(day(dayOffset), start.addSecs(minutes * 60));
        record.plannedMinutes = minutes;
        const auto stored = workspace.addPlannedSession(record);
        if (!stored) {
            return fail(QStringLiteral("addPlannedSession failed"));
        }
        count("plannedSessions");
        return true;
    }

    bool plannedSessionRelative(const QString &responsibilityId, int minutesFromNow, int minutes)
    {
        const QDateTime start = QDateTime::currentDateTime().addSecs(minutesFromNow * 60);
        persistence::PlannedSessionRecord record;
        record.responsibilityId = responsibilityId.toStdString();
        record.startsAt = core::Instant(std::chrono::seconds(start.toSecsSinceEpoch()));
        record.endsAt = core::Instant(std::chrono::seconds(start.addSecs(minutes * 60).toSecsSinceEpoch()));
        record.plannedMinutes = minutes;
        const auto stored = workspace.addPlannedSession(record);
        if (!stored) {
            return fail(QStringLiteral("addPlannedSession failed"));
        }
        count("plannedSessions");
        return true;
    }

    QString participant(const QString &name, const QString &zone)
    {
        const QString errorText = facade.addParticipant(name, zone);
        if (!errorText.isEmpty()) {
            return QString();
        }
        count("participants");
        for (const auto &item : facade.coordination()) {
            if (item.title == name) {
                return item.id;
            }
        }
        return QString();
    }

    bool availability(const QString &participantId, const QString &text)
    {
        if (participantId.isEmpty()) {
            return false;
        }
        return facadeDone(facade.importAvailabilityFromText(participantId, text), "importAvailabilityFromText");
    }

    bool skill(const QString &participantId, const QString &name, int level)
    {
        return facadeDone(facade.addParticipantSkill(participantId, name, level), "addParticipantSkill");
    }

    bool role(const QString &participantId, const QString &name)
    {
        return facadeDone(facade.addParticipantRole(participantId, name), "addParticipantRole");
    }

    bool commitment(const QString &participantId, const QString &text, int weekday,
                    const QTime &begin, const QTime &end, bool negotiable)
    {
        return facadeDone(
            facade.addParticipantCommitment(participantId, text, weekday, begin, end, negotiable),
            "addParticipantCommitment");
    }

    bool preference(const QString &participantId, int maxSessions, const QString &subject,
                    const QString &interests)
    {
        return facadeDone(
            facade.setTutoringPreference(participantId, maxSessions, subject, interests),
            "setTutoringPreference");
    }

    bool request(const QString &studentId, const QString &subject, int preferred, int minimum)
    {
        return facadeDone(
            facade.addStudentRequest(studentId, subject, preferred, minimum), "addStudentRequest");
    }

    QString scenario(const QString &name)
    {
        const QString errorText = facade.createScenario(name);
        if (!errorText.isEmpty()) {
            return QString();
        }
        count("scenarios");
        for (const auto &item : facade.scenarios()) {
            if (item.name == name) {
                return item.id;
            }
        }
        return QString();
    }

    bool scenarioChange(const QString &scenarioId, const QString &kind, const QString &entityId,
                        const QString &field, const QString &value)
    {
        return facadeDone(facade.addScenarioChange(scenarioId, kind, entityId, field, value),
                          "addScenarioChange");
    }

    bool benefitModel(const QString &key, const QString &name, const QString &description,
                      const QString &formula)
    {
        persistence::BenefitModelRecord record;
        record.modelKey = key.toStdString();
        record.name = name.toStdString();
        record.description = description.toStdString();
        record.formula = formula.toStdString();
        const auto stored = workspace.saveBenefitModel(record);
        if (!stored) {
            return fail(QStringLiteral("saveBenefitModel(%1) failed").arg(name));
        }
        return true;
    }

    QString resource(const QString &name, const QString &kind, int capacity, const QString &location,
                     const QString &features, int setupMinutes)
    {
        const QString errorText = facade.addResource(name, kind, capacity, location, features, setupMinutes);
        if (!errorText.isEmpty()) {
            return QString();
        }
        count("resources");
        for (const auto &item : facade.resources()) {
            if (item.name == name) {
                return item.id;
            }
        }
        return QString();
    }

    bool resourceWindow(const QString &resourceId, int dayOffset, const QTime &start, int minutes)
    {
        return facadeDone(
            facade.addResourceAvailability(resourceId, QDateTime(day(dayOffset), start),
                                           QDateTime(day(dayOffset), start.addSecs(minutes * 60))),
            "addResourceAvailability");
    }

    bool actualSession(const QString &responsibilityId, int dayOffset, const QTime &start, int minutes,
                       double progress)
    {
        const auto started = workspace.startActualSession(responsibilityId.toStdString(), std::nullopt,
                                                         at(day(dayOffset), start));
        if (!started) {
            return fail(QStringLiteral("startActualSession failed"));
        }
        const auto finished = workspace.finishActualSession(
            started.value().id, at(day(dayOffset), start.addSecs(minutes * 60)), progress,
            std::string("completed"));
        if (!finished) {
            return fail(QStringLiteral("finishActualSession failed"));
        }
        return true;
    }

    bool gradingPolicy(const QString &courseId, const QString &name,
                       const QList<QPair<QString, double>> &categories)
    {
        auto connection = persistence::Connection::open(workspace.info().path,
                                                        persistence::OpenMode::ReadWrite);
        if (!connection) {
            return fail(QStringLiteral("cannot open a second connection for grading data"));
        }
        persistence::GradingPolicyRepository repository(connection.value());
        persistence::GradingPolicyRecord policy;
        policy.courseId = courseId.toStdString();
        policy.name = name.toStdString();
        const auto stored = repository.insert(policy);
        if (!stored) {
            return fail(QStringLiteral("grading policy insert failed"));
        }
        for (const auto &[categoryName, weight] : categories) {
            persistence::GradingCategoryRecord category;
            category.policyId = stored.value().id;
            category.name = categoryName.toStdString();
            category.weight = weight;
            if (!repository.upsertCategory(category)) {
                return fail(QStringLiteral("grading category insert failed"));
            }
        }
        return true;
    }

    bool decisionRun(const QString &question, const QStringList &options)
    {
        auto connection = persistence::Connection::open(workspace.info().path,
                                                        persistence::OpenMode::ReadWrite);
        if (!connection) {
            return fail(QStringLiteral("cannot open a second connection for decision data"));
        }
        persistence::DecisionRunRepository runs(connection.value());
        persistence::DecisionRunRecord run;
        run.question = question.toStdString();
        run.status = "completed";
        const auto stored = runs.insert(run);
        if (!stored) {
            return fail(QStringLiteral("decision run insert failed"));
        }
        persistence::DecisionResultRepository results(connection.value());
        double score = 0.9;
        std::int64_t rank = 1;
        for (const QString &option : options) {
            persistence::DecisionResultRecord result;
            result.runId = stored.value().id;
            result.optionLabel = option.toStdString();
            result.score = score;
            result.scoreRank = rank++;
            if (!results.insert(result)) {
                return fail(QStringLiteral("decision result insert failed"));
            }
            score -= 0.2;
        }
        return true;
    }

    bool calibrationProposal(const QString &modelKey, const QString &name, const QString &payload,
                             const QString &rationale)
    {
        auto connection = persistence::Connection::open(workspace.info().path,
                                                        persistence::OpenMode::ReadWrite);
        if (!connection) {
            return fail(QStringLiteral("cannot open a second connection for calibration data"));
        }
        const std::string sql = "INSERT OR IGNORE INTO calibration_models(id, model_key, name) VALUES('"
            + modelKey.toStdString() + "', '" + modelKey.toStdString() + "', '" + name.toStdString() + "');";
        if (!connection.value().execute(sql).ok()) {
            return fail(QStringLiteral("calibration model insert failed"));
        }
        persistence::CalibrationProposalRepository repository(connection.value());
        persistence::CalibrationProposalRecord record;
        record.calibrationModelId = modelKey.toStdString();
        record.status = "submitted";
        record.payload = payload.toStdString();
        record.rationale = rationale.toStdString();
        if (!repository.insert(record)) {
            return fail(QStringLiteral("calibration proposal insert failed"));
        }
        return true;
    }
};

bool seedHighSchool(Ctx &ctx)
{
    const QString chemistry = ctx.course(QStringLiteral("CHEM-AP"), QStringLiteral("AP Chemistry"), 1.0);
    const QString calculus = ctx.course(QStringLiteral("CALC-BC"), QStringLiteral("AP Calculus BC"), 1.0);
    const QString english = ctx.course(QStringLiteral("ENG-11"), QStringLiteral("English Literature"), 1.0);
    const QString history = ctx.course(QStringLiteral("HIST-EU"), QStringLiteral("European History"), 1.0);
    if (chemistry.isEmpty() || calculus.isEmpty() || english.isEmpty() || history.isEmpty()) {
        return false;
    }
    if (!ctx.grade(chemistry, 82, 100) || !ctx.grade(calculus, 91, 100) || !ctx.grade(english, 88, 100)
        || !ctx.grade(history, 76, 100)) {
        return false;
    }
    if (!ctx.gradingPolicy(chemistry, QStringLiteral("AP Chemistry weighted"),
                           {{QStringLiteral("Exams"), 50.0}, {QStringLiteral("Quizzes"), 20.0},
                            {QStringLiteral("Homework"), 30.0}})) {
        return false;
    }
    ctx.assessment(chemistry, QStringLiteral("AP Chemistry unit assessment"), QStringLiteral("exam"),
                   QStringLiteral("Exams"), 2, 100, 30, 180, QStringLiteral("planned"), 55);
    ctx.assessment(calculus, QStringLiteral("Calculus quiz"), QStringLiteral("quiz"),
                   QStringLiteral("Quizzes"), 1, 40, 10, 45, QStringLiteral("planned"), 70);
    ctx.assessment(english, QStringLiteral("Poetry essay"), QStringLiteral("essay"),
                   QStringLiteral("Essays"), 3, 50, 15, 20, QStringLiteral("planned"), 80);
    ctx.assessment(history, QStringLiteral("European History exam"), QStringLiteral("exam"),
                   QStringLiteral("Exams"), 4, 100, 25, 120, QStringLiteral("planned"), 40);

    ctx.responsibility(QStringLiteral("Chemistry titration practice"), QStringLiteral("academics"),
                       QStringLiteral("In progress"), 2, QStringLiteral("Problem set plus lab summary"), 90, 80, 90);
    ctx.responsibility(QStringLiteral("Calculus problem set"), QStringLiteral("academics"),
                       QStringLiteral("Not started"), 1, QStringLiteral("Due tomorrow"), 70, 60, 45);
    ctx.responsibility(QStringLiteral("History reading"), QStringLiteral("academics"),
                       QStringLiteral("Not started"), 3, QStringLiteral("Chapters 7-9"), 60, 40, 60);
    ctx.responsibility(QStringLiteral("Club registration"), QStringLiteral("administrative"),
                       QStringLiteral("Not started"), 0, QStringLiteral("Final deadline tonight"), 30, 95, 5);
    ctx.responsibility(QStringLiteral("Research project summary"), QStringLiteral("research"),
                       QStringLiteral("In progress"), 5, QStringLiteral("A teammate is waiting"), 65, 35, 60);
    const QString essay = ctx.responsibility(QStringLiteral("English essay draft"), QStringLiteral("academics"),
                                            QStringLiteral("Not started"), 3, QString(), 50, 50, 40);
    if (essay.isEmpty()) {
        return false;
    }

    ctx.event(QStringLiteral("Chemistry lecture"), 0, QTime(8, 30), 90);
    ctx.event(QStringLiteral("Club meeting"), 0, QTime(16, 30), 60);
    ctx.event(QStringLiteral("Study group"), 1, QTime(15, 30), 120);
    ctx.event(QStringLiteral("History seminar"), 2, QTime(10, 0), 60);

    ctx.plannedSession(essay, 0, QTime(18, 0), 45);
    ctx.plannedSession(essay, 1, QTime(17, 0), 45);
    if (!ctx.actualSession(essay, -1, QTime(18, 0), 52, 0.4)) {
        return false;
    }
    if (!ctx.actualSession(essay, -2, QTime(17, 30), 38, 0.3)) {
        return false;
    }

    const QString scenario = ctx.scenario(QStringLiteral("Skip history tonight"));
    if (!scenario.isEmpty()) {
        ctx.scenarioChange(scenario, QStringLiteral("responsibility"), essay,
                           QStringLiteral("estimatedEffortMinutes"), QStringLiteral("90"));
    }
    ctx.benefitModel(QStringLiteral("prep-knee"), QStringLiteral("Preparation curve"),
                     QStringLiteral("Diminishing returns after the first hour"),
                     QStringLiteral("pointsPerHour=40;kneeHours=1;diminishing=0.55;maxImprovement=18"));
    return true;
}

bool seedExamPreparation(Ctx &ctx)
{
    const QString math = ctx.course(QStringLiteral("MATH-201"), QStringLiteral("Linear Algebra"), 5.0);
    const QString physics = ctx.course(QStringLiteral("PHYS-102"), QStringLiteral("Physics II"), 4.0);
    const QString chem = ctx.course(QStringLiteral("CHEM-101"), QStringLiteral("General Chemistry"), 4.0);
    if (math.isEmpty() || physics.isEmpty() || chem.isEmpty()) {
        return false;
    }
    ctx.grade(math, 71, 100);
    ctx.grade(physics, 64, 100);
    ctx.grade(chem, 78, 100);
    for (const QString &course : {math, physics, chem}) {
        if (!ctx.gradingPolicy(course, QStringLiteral("Weighted finals"),
                               {{QStringLiteral("Exams"), 60.0}, {QStringLiteral("Homework"), 40.0}})) {
            return false;
        }
    }
    ctx.assessment(math, QStringLiteral("Linear algebra final"), QStringLiteral("exam"),
                   QStringLiteral("Exams"), 1, 100, 40, 240, QStringLiteral("planned"), 30);
    ctx.assessment(physics, QStringLiteral("Physics final"), QStringLiteral("exam"),
                   QStringLiteral("Exams"), 2, 100, 35, 200, QStringLiteral("planned"), 25);
    ctx.assessment(chem, QStringLiteral("Chemistry final"), QStringLiteral("exam"),
                   QStringLiteral("Exams"), 3, 100, 35, 150, QStringLiteral("planned"), 45);

    const QString mathReview = ctx.responsibility(
        QStringLiteral("Linear algebra final review"), QStringLiteral("academics"),
        QStringLiteral("In progress"), 1, QStringLiteral("Two problem sets left"), 95, 90, 150);
    ctx.responsibility(QStringLiteral("Physics formula sheet"), QStringLiteral("academics"),
                       QStringLiteral("Not started"), 2, QString(), 85, 85, 60);
    ctx.responsibility(QStringLiteral("Chemistry lab notebook"), QStringLiteral("academics"),
                       QStringLiteral("In progress"), 3, QString(), 70, 65, 45);
    ctx.responsibility(QStringLiteral("Sleep before the final"), QStringLiteral("personal"),
                       QStringLiteral("Planned"), 1, QStringLiteral("Protected rest"), 80, 40, 480);
    if (mathReview.isEmpty()) {
        return false;
    }
    ctx.event(QStringLiteral("Review session"), 1, QTime(19, 0), 90);
    ctx.plannedSession(mathReview, 0, QTime(20, 0), 120);
    ctx.plannedSession(mathReview, 0, QTime(22, 15), 60);
    if (!ctx.plannedSessionRelative(mathReview, 30, 45)) {
        return false;
    }
    if (!ctx.actualSession(mathReview, -1, QTime(20, 0), 145, 0.5)) {
        return false;
    }
    return true;
}

bool seedClubLeader(Ctx &ctx)
{
    struct Member {
        const char *name;
        const char *zone;
        const char *role;
        const char *skill;
        const char *availability;
    };
    const Member members[] = {
        {"Mira", "Europe/Berlin", "President", "Event planning", "Monday: 16:00-18:00 available\nWednesday: 16:00-18:00 available"},
        {"Jonas", "Europe/Berlin", "Treasurer", "Budgeting", "Monday: 16:00-17:00 available\nFriday: 15:00-17:00 available"},
        {"Amara", "Europe/Berlin", "Secretary", "Minutes", "Tuesday: 16:00-18:00 available\nThursday: 16:00-18:00 available"},
        {"Levi", "Europe/Berlin", "Member", "Design", "Wednesday: 17:00-19:00 available"},
        {"Sofia", "Europe/Berlin", "Member", "Logistics", "Monday: 17:00-19:00 available\nFriday: 15:00-18:00 available"},
        {"Noah", "Europe/Berlin", "Member", "Public speaking", "Tuesday: 17:00-19:00 available\nThursday: 17:00-19:00 available"},
    };
    for (const Member &member : members) {
        const QString id = ctx.participant(QString::fromLatin1(member.name), QString::fromLatin1(member.zone));
        if (id.isEmpty()) {
            return false;
        }
        ctx.role(id, QString::fromLatin1(member.role));
        ctx.skill(id, QString::fromLatin1(member.skill), 3);
        ctx.availability(id, QString::fromLatin1(member.availability));
        if (!ctx.commitment(id, QStringLiteral("Orchestra rehearsal"), 3, QTime(17, 0), QTime(19, 0), false)) {
            return false;
        }
    }
    const QString room = ctx.resource(QStringLiteral("Workshop room"), QStringLiteral("room"), 24,
                                      QStringLiteral("Building B, 2.03"),
                                      QStringLiteral("projector, whiteboard"), 15);
    if (!room.isEmpty()) {
        ctx.resourceWindow(room, 0, QTime(16, 0), 180);
        ctx.resourceWindow(room, 2, QTime(16, 0), 180);
    }
    const QString agenda = ctx.responsibility(QStringLiteral("Prepare workshop agenda"), QStringLiteral("organization"),
                                             QStringLiteral("In progress"), 2, QString(), 85, 70, 45);
    ctx.responsibility(QStringLiteral("Submit club budget"), QStringLiteral("organization"),
                       QStringLiteral("Not started"), 4, QStringLiteral("Treasurer needs the numbers"), 90, 60, 60);
    ctx.event(QStringLiteral("Club meeting"), 0, QTime(16, 30), 60);
    const QString scenario = ctx.scenario(QStringLiteral("Cancel Friday rehearsal"));
    if (!scenario.isEmpty() && !agenda.isEmpty()) {
        ctx.scenarioChange(scenario, QStringLiteral("responsibility"), agenda,
                           QStringLiteral("status"), QStringLiteral("Done"));
    }
    return true;
}

bool seedTutoringCoordinator(Ctx &ctx)
{
    const QString ada = ctx.participant(QStringLiteral("Ada"), QStringLiteral("Europe/Berlin"));
    const QString ben = ctx.participant(QStringLiteral("Ben"), QStringLiteral("Europe/Berlin"));
    const QString chloe = ctx.participant(QStringLiteral("Chloe"), QStringLiteral("Europe/Berlin"));
    const QString dmitri = ctx.participant(QStringLiteral("Dmitri"), QStringLiteral("Europe/Berlin"));
    const QString emma = ctx.participant(QStringLiteral("Emma"), QStringLiteral("Europe/Berlin"));
    if (ada.isEmpty() || ben.isEmpty() || chloe.isEmpty() || dmitri.isEmpty() || emma.isEmpty()) {
        return false;
    }
    ctx.skill(ada, QStringLiteral("Algebra"), 5);
    ctx.skill(ada, QStringLiteral("Chemistry"), 3);
    ctx.skill(ben, QStringLiteral("Chemistry"), 5);
    ctx.preference(ada, 4, QStringLiteral("Algebra"), QStringLiteral("problem solving"));
    ctx.preference(ben, 3, QStringLiteral("Chemistry"), QStringLiteral("lab practice"));
    ctx.availability(ada, QStringLiteral("Monday: 15:00-18:00 available\nWednesday: 15:00-18:00 available"));
    ctx.availability(ben, QStringLiteral("Tuesday: 15:00-18:00 available\nThursday: 16:00-19:00 available"));
    ctx.availability(chloe, QStringLiteral("Monday: 16:00-18:00 available\nWednesday: 16:00-18:00 available"));
    ctx.availability(dmitri, QStringLiteral("Tuesday: 15:00-17:00 available\nThursday: 16:00-18:00 available"));
    ctx.availability(emma, QStringLiteral("Monday: 17:00-19:00 available\nThursday: 16:00-18:00 available"));
    if (!ctx.commitment(ada, QStringLiteral("Lecture"), 1, QTime(15, 0), QTime(16, 0), false)
        || !ctx.commitment(ben, QStringLiteral("Lab"), 2, QTime(15, 0), QTime(16, 0), false)) {
        return false;
    }
    ctx.request(chloe, QStringLiteral("Algebra"), 60, 30);
    ctx.request(dmitri, QStringLiteral("Chemistry"), 90, 45);
    ctx.request(emma, QStringLiteral("Algebra"), 45, 30);
    const QString room = ctx.resource(QStringLiteral("Tutoring room 1"), QStringLiteral("room"), 4,
                                      QStringLiteral("Library, 1.12"), QStringLiteral("whiteboard"), 5);
    if (!room.isEmpty()) {
        ctx.resourceWindow(room, 0, QTime(15, 0), 240);
        ctx.resourceWindow(room, 1, QTime(15, 0), 240);
        ctx.resourceWindow(room, 3, QTime(16, 0), 180);
    }
    ctx.responsibility(QStringLiteral("Match tutoring requests"), QStringLiteral("organization"),
                       QStringLiteral("In progress"), 1, QString(), 80, 75, 30);
    return true;
}

bool seedResearchTeam(Ctx &ctx)
{
    const QString paper = ctx.course(QStringLiteral("RES-01"), QStringLiteral("Research seminar"), 0.0);
    if (paper.isEmpty()) {
        return false;
    }
    ctx.assessment(paper, QStringLiteral("Draft paper"), QStringLiteral("project"),
                   QStringLiteral("Deliverables"), 5, 100, 50, 300);
    const QString team[] = {"Ines", "Karim", "Lucia", "Theo"};
    for (const QString &name : team) {
        const QString id = ctx.participant(name, QStringLiteral("UTC"));
        if (id.isEmpty()) {
            return false;
        }
        ctx.availability(id, QStringLiteral("Monday: 14:00-16:00 available\nThursday: 10:00-12:00 available"));
    }
    const QString draft = ctx.responsibility(QStringLiteral("Revise the methods section"),
                                            QStringLiteral("research"), QStringLiteral("In progress"), 2,
                                            QStringLiteral("Supervisor comments are in"), 85, 70, 90);
    ctx.responsibility(QStringLiteral("Run the final experiment"), QStringLiteral("research"),
                       QStringLiteral("Not started"), 4, QStringLiteral("Lab booked"), 90, 65, 180);
    ctx.responsibility(QStringLiteral("Read the related work"), QStringLiteral("research"),
                       QStringLiteral("In progress"), 6, QString(), 60, 30, 120);
    ctx.responsibility(QStringLiteral("Team meeting notes"), QStringLiteral("organization"),
                       QStringLiteral("Not started"), 1, QString(), 40, 50, 20);
    ctx.event(QStringLiteral("Research team standup"), 1, QTime(10, 0), 30);
    ctx.event(QStringLiteral("Supervisor review"), 3, QTime(14, 0), 60);
    if (!draft.isEmpty()) {
        ctx.plannedSession(draft, 0, QTime(14, 0), 90);
    }
    return true;
}

bool seedDisruptionRecovery(Ctx &ctx)
{
    const QString lab = ctx.responsibility(QStringLiteral("Finish lab report"), QStringLiteral("academics"),
                                           QStringLiteral("In progress"), 0, QStringLiteral("Due tonight"), 90, 95, 120);
    const QString reading = ctx.responsibility(QStringLiteral("Read chapter 6"), QStringLiteral("academics"),
                                               QStringLiteral("Not started"), 1, QString(), 55, 45, 60);
    const QString meeting = ctx.responsibility(QStringLiteral("Prepare project meeting"), QStringLiteral("organization"),
                                              QStringLiteral("Not started"), 1, QString(), 70, 70, 45);
    if (lab.isEmpty() || reading.isEmpty() || meeting.isEmpty()) {
        return false;
    }
    ctx.plannedSession(lab, 0, QTime(16, 0), 120);
    ctx.plannedSession(reading, 0, QTime(18, 15), 60);
    ctx.plannedSession(meeting, 0, QTime(19, 30), 45);
    ctx.event(QStringLiteral("Unexpected team call"), 0, QTime(17, 0), 90);
    ctx.event(QStringLiteral("Dentist"), 0, QTime(19, 0), 60);
    ctx.responsibility(QStringLiteral("Shorten tomorrow's plan"), QStringLiteral("organization"),
                       QStringLiteral("Planned"), 1, QString(), 50, 60, 15);
    return true;
}

bool seedDecisionUncertainty(Ctx &ctx)
{
    const QString project = ctx.responsibility(QStringLiteral("Choose the capstone topic"), QStringLiteral("decisions"),
                                               QStringLiteral("In progress"), 3, QStringLiteral("Four viable options"), 95, 80, 120);
    const QString internship = ctx.responsibility(QStringLiteral("Decide on the internship offer"), QStringLiteral("decisions"),
                                                  QStringLiteral("In progress"), 2, QStringLiteral("Exploding deadline"), 90, 90, 60);
    ctx.responsibility(QStringLiteral("Ask the advisor"), QStringLiteral("decisions"),
                       QStringLiteral("Not started"), 1, QStringLiteral("Missing information"), 60, 70, 30);
    const QString tradeoff = ctx.responsibility(QStringLiteral("Rebalance study time"), QStringLiteral("decisions"),
                                               QStringLiteral("Not started"), 2, QString(), 75, 55, 90);
    if (project.isEmpty() || internship.isEmpty() || tradeoff.isEmpty()) {
        return false;
    }
    ctx.benefitModel(QStringLiteral("capstone"), QStringLiteral("Capstone value"),
                     QStringLiteral("Expected learning value with diminishing returns"),
                     QStringLiteral("pointsPerHour=30;kneeHours=2;diminishing=0.6;maxImprovement=25"));
    ctx.benefitModel(QStringLiteral("career"), QStringLiteral("Career impact"),
                     QStringLiteral("Weighs uncertainty and irreversibility"),
                     QStringLiteral("pointsPerHour=20;kneeHours=1;diminishing=0.4;maxImprovement=40"));
    const QString scenario = ctx.scenario(QStringLiteral("Take the internship"));
    if (!scenario.isEmpty()) {
        ctx.scenarioChange(scenario, QStringLiteral("responsibility"), internship,
                           QStringLiteral("status"), QStringLiteral("Done"));
    }
    const QString scenario2 = ctx.scenario(QStringLiteral("Stay for the capstone"));
    if (!scenario2.isEmpty()) {
        ctx.scenarioChange(scenario2, QStringLiteral("responsibility"), project,
                           QStringLiteral("estimatedEffortMinutes"), QStringLiteral("240"));
    }
    if (!ctx.decisionRun(QStringLiteral("Which capstone topic?"),
                         {QStringLiteral("Distributed systems"), QStringLiteral("Formal verification"),
                          QStringLiteral("Human factors")})) {
        return false;
    }
    if (!ctx.decisionRun(QStringLiteral("Internship or capstone?"),
                         {QStringLiteral("Take the internship"), QStringLiteral("Stay for the capstone")})) {
        return false;
    }
    if (!ctx.calibrationProposal(QStringLiteral("duration.estimate"), QStringLiteral("Duration estimate"),
                                 QStringLiteral("1.18"),
                                 QStringLiteral("Recorded sessions ran 18% longer than estimated."))) {
        return false;
    }
    return true;
}

} // namespace

QStringList datasetNames()
{
    return {QStringLiteral("high-school"), QStringLiteral("exam-preparation"),
            QStringLiteral("club-leader"), QStringLiteral("tutoring-coordinator"),
            QStringLiteral("research-team"), QStringLiteral("disruption-recovery"),
            QStringLiteral("decision-uncertainty")};
}

SeedResult seedDataset(const QString &name, ApplicationWorkspaceFacade &facade,
                       Workspace &workspace, const QDate &anchor)
{
    Ctx ctx{facade, workspace, anchor, {}, QString()};
    bool ok = false;
    if (name == QLatin1String("high-school")) {
        ok = seedHighSchool(ctx);
    } else if (name == QLatin1String("exam-preparation")) {
        ok = seedExamPreparation(ctx);
    } else if (name == QLatin1String("club-leader")) {
        ok = seedClubLeader(ctx);
    } else if (name == QLatin1String("tutoring-coordinator")) {
        ok = seedTutoringCoordinator(ctx);
    } else if (name == QLatin1String("research-team")) {
        ok = seedResearchTeam(ctx);
    } else if (name == QLatin1String("disruption-recovery")) {
        ok = seedDisruptionRecovery(ctx);
    } else if (name == QLatin1String("decision-uncertainty")) {
        ok = seedDecisionUncertainty(ctx);
    } else {
        return {false, QStringLiteral("unknown dataset '%1'").arg(name), {}};
    }
    if (!ok) {
        return {false, ctx.error.isEmpty() ? QStringLiteral("dataset failed") : ctx.error, ctx.summary};
    }
    ctx.summary[QStringLiteral("persona")] = name;
    ctx.summary[QStringLiteral("anchor")] = anchor.toString(Qt::ISODate);
    return {true, {}, ctx.summary};
}

} // namespace equilorien::demo
