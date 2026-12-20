#include "core/NullWorkspaceFacade.h"

#include <QObject>

namespace equilorien::desktop {

WorkspaceStatus NullWorkspaceFacade::status() const
{
    return {};
}

bool NullWorkspaceFacade::canEdit() const
{
    return false;
}

QList<ScheduleEntry> NullWorkspaceFacade::schedule(const QDate &, const QDate &) const
{
    return {};
}

QList<ResponsibilitySummary> NullWorkspaceFacade::responsibilities() const
{
    return {};
}

QList<CourseSummary> NullWorkspaceFacade::courses() const
{
    return {};
}

QList<DecisionSummary> NullWorkspaceFacade::decisions() const
{
    return {};
}

QList<ScenarioSummary> NullWorkspaceFacade::scenarios() const
{
    return {};
}

QList<CoordinationSummary> NullWorkspaceFacade::coordination() const
{
    return {};
}

QList<InsightSummary> NullWorkspaceFacade::insights() const
{
    return {};
}

QList<AssessmentSummary> NullWorkspaceFacade::assessments() const
{
    return {};
}

QString NullWorkspaceFacade::createResponsibility(
    const QString &,
    const QString &,
    const QString &,
    const QDate &,
    const QString &,
    int,
    int,
    int)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::updateResponsibility(const QString &, const QString &, const QString &)
{
    return QObject::tr("No workspace is open.");
}

QList<ScenarioChangeView> NullWorkspaceFacade::scenarioChanges(const QString &) const
{
    return {};
}

QString NullWorkspaceFacade::createScenario(const QString &)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::duplicateScenario(const QString &)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::renameScenario(const QString &, const QString &)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::discardScenario(const QString &)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::validateScenarioApply(const QString &, QList<ScenarioChangeView> *)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::applyScenario(const QString &)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::addParticipant(const QString &, const QString &)
{
    return QObject::tr("Participants are not available without a workspace.");
}

QString NullWorkspaceFacade::importAvailabilityFromText(const QString &, const QString &)
{
    return QObject::tr("Availability import is not available without a workspace.");
}

MeetingPlanView NullWorkspaceFacade::planMeeting(const QStringList &, int, const QDate &, const QDate &, int,
                                                 const QString &) const
{
    MeetingPlanView plan;
    plan.explanation = QObject::tr("Coordination is not available without a workspace.");
    return plan;
}

QList<ParticipantProfileView> NullWorkspaceFacade::participantProfiles() const { return {}; }

QString NullWorkspaceFacade::addParticipantSkill(const QString&, const QString&, int)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QString NullWorkspaceFacade::addParticipantRole(const QString&, const QString&)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QString NullWorkspaceFacade::addParticipantCommitment(const QString&, const QString&, int, const QTime&, const QTime&,
                                                      bool)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QString NullWorkspaceFacade::setTutoringPreference(const QString&, int, const QString&, const QString&)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QList<StudentRequestView> NullWorkspaceFacade::studentRequests() const { return {}; }

QString NullWorkspaceFacade::addStudentRequest(const QString&, const QString&, int, int)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QString NullWorkspaceFacade::removeStudentRequest(const QString&)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

TutoringAllocationView NullWorkspaceFacade::planTutoring(const QDate&, const QDate&, int) const
{
    TutoringAllocationView view;
    view.explanation = QObject::tr("Coordination is not available without a workspace.");
    return view;
}

QString NullWorkspaceFacade::applyTutoringMatch(const TutoringMatchView&)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QList<TutoringAssignmentView> NullWorkspaceFacade::tutoringAssignments() const { return {}; }

QString NullWorkspaceFacade::cancelTutoringAssignment(const QString&)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

TutoringAllocationView NullWorkspaceFacade::tutoringRescheduleOptions(const QString&, const QDate&, const QDate&) const
{
    TutoringAllocationView view;
    view.explanation = QObject::tr("Coordination is not available without a workspace.");
    return view;
}

QString NullWorkspaceFacade::reassignTutoring(const QString&, const QDateTime&, int)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

ClubAllocationView NullWorkspaceFacade::planClubGroups(int, int, int, bool, bool, const QString&, const QDate&,
                                                       const QDate&) const
{
    return {};
}

QString NullWorkspaceFacade::applyClubGroups(const QList<ClubGroupProposalView>&)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QList<ResourceSummary> NullWorkspaceFacade::resources() const { return {}; }

QString NullWorkspaceFacade::addResource(const QString&, const QString&, int, const QString&, const QString&, int)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QString NullWorkspaceFacade::addResourceAvailability(const QString&, const QDateTime&, const QDateTime&)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

RoomAllocationView NullWorkspaceFacade::planRooms(const QList<RoomRequestInput>&) const
{
    RoomAllocationView view;
    view.explanation = QObject::tr("Coordination is not available without a workspace.");
    return view;
}

QString NullWorkspaceFacade::bookRooms(const QList<RoomOptionView>&)
{
    return QObject::tr("Coordination is not available without a workspace.");
}

QStringList NullWorkspaceFacade::coordinationConflicts() const { return {}; }

QList<CoordinationSummary> NullWorkspaceFacade::coordinationFairness() const { return {}; }

QString NullWorkspaceFacade::acceptCalibration(const QString &)
{
    return QObject::tr("Calibration is not available without a workspace.");
}

QString NullWorkspaceFacade::rejectCalibration(const QString &)
{
    return QObject::tr("Calibration is not available without a workspace.");
}

QString NullWorkspaceFacade::modifyCalibration(const QString &, double)
{
    return QObject::tr("Calibration is not available without a workspace.");
}

QString NullWorkspaceFacade::resetCalibration(const QString &)
{
    return QObject::tr("Calibration is not available without a workspace.");
}

QString NullWorkspaceFacade::openWorkspace(const QString &)
{
    return QObject::tr("Opening a workspace requires the application backend.");
}

QString NullWorkspaceFacade::openWorkspaceReadOnly(const QString &)
{
    return QObject::tr("Opening a workspace requires the application backend.");
}

QString NullWorkspaceFacade::importExternalData(const QString &)
{
    return QObject::tr("Importing requires the application backend.");
}

QString NullWorkspaceFacade::seedDemonstration()
{
    return QObject::tr("The demonstration workspace requires the application backend.");
}

QList<WorkspaceFacade::BackupEntry> NullWorkspaceFacade::backups() const
{
    return {};
}

QString NullWorkspaceFacade::createBackup()
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::restoreBackupTo(const QString &, const QString &)
{
    return QObject::tr("Restoring requires the application backend.");
}

bool NullWorkspaceFacade::hasActiveSession() const
{
    return false;
}

QDateTime NullWorkspaceFacade::activeSessionStartedAt() const
{
    return {};
}

QString NullWorkspaceFacade::startSession(const QString &)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::finishActiveSession(double)
{
    return QObject::tr("No session is running.");
}

QString NullWorkspaceFacade::deferEntry(const QString &)
{
    return QObject::tr("No workspace is open.");
}

QStringList NullWorkspaceFacade::deferredEntries(const QDate &) const
{
    return {};
}

QVector<QVector<int>> NullWorkspaceFacade::availabilityHeatmap(const QDate &) const
{
    return {};
}

QList<SessionEntry> NullWorkspaceFacade::sessions(const QDate &, const QDate &) const
{
    return {};
}

QString NullWorkspaceFacade::pauseActiveSession(double)
{
    return QObject::tr("No session is running.");
}

QString NullWorkspaceFacade::extendEntry(const QString &, int)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::editEntryDuration(const QString &, int)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::splitRemaining(const QString &, int)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::moveEntry(const QString &, const QDate &, const QTime &)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::lockEntry(const QString &, bool)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::createEvent(const QString &, const QDate &, const QTime &, int)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::recordActualSession(const QString &, int, double)
{
    return QObject::tr("No workspace is open.");
}

PlanRevisionView NullWorkspaceFacade::previewPlanRevision(const QString &, int)
{
    PlanRevisionView view;
    view.reason = QObject::tr("A revised plan requires an open workspace.");
    return view;
}

QString NullWorkspaceFacade::applyPlanRevision()
{
    return QObject::tr("A revised plan requires an open workspace.");
}

bool NullWorkspaceFacade::hasRecurrenceSeries(const QString &) const
{
    return false;
}

QString NullWorkspaceFacade::createRecurrenceSeries(
    const QString &, const QDate &, const QTime &, int, const QString &, int)
{
    return QObject::tr("Recurrence requires an open workspace.");
}

QList<RecurrenceOccurrenceView> NullWorkspaceFacade::recurrenceOccurrences(const QString &, const QDate &,
                                                                           const QDate &) const
{
    return {};
}

QString NullWorkspaceFacade::excludeOccurrence(const QString &, const QDate &)
{
    return QObject::tr("Recurrence requires an open workspace.");
}

QString NullWorkspaceFacade::moveOccurrence(const QString &, const QDate &, const QDate &)
{
    return QObject::tr("Recurrence requires an open workspace.");
}

QString NullWorkspaceFacade::restoreOccurrence(const QString &, const QDate &)
{
    return QObject::tr("Recurrence requires an open workspace.");
}

QList<ReminderView> NullWorkspaceFacade::reminders(const QDate &, const QDate &) const
{
    return {};
}

QString NullWorkspaceFacade::createReminder(const QString &, const QDateTime &)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::snoozeReminder(const QString &, int)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::completeReminder(const QString &)
{
    return QObject::tr("No workspace is open.");
}

bool NullWorkspaceFacade::responsibilityRemindersEnabled(const QString &) const
{
    return false;
}

QString NullWorkspaceFacade::setResponsibilityRemindersEnabled(const QString &, bool)
{
    return QObject::tr("No workspace is open.");
}

QPair<QTime, QTime> NullWorkspaceFacade::quietHours() const
{
    return {QTime(), QTime()};
}

QString NullWorkspaceFacade::setQuietHours(const QTime &, const QTime &)
{
    return QObject::tr("No workspace is open.");
}

QList<FollowUpView> NullWorkspaceFacade::followUps(const QDate &, const QDate &) const
{
    return {};
}

QList<FollowUpView> NullWorkspaceFacade::openFollowUps() const
{
    return {};
}

QString NullWorkspaceFacade::createFollowUp(const QString &, const QString &, const QDateTime &, const QString &, int)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::acknowledgeFollowUp(const QString &)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::dismissFollowUp(const QString &)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::completeFollowUp(const QString &)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::rescheduleFollowUp(const QString &, const QDateTime &)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::removeFollowUp(const QString &)
{
    return QObject::tr("No workspace is open.");
}

QList<GradingCategoryView> NullWorkspaceFacade::gradingCategories(const QString &) const
{
    return {};
}

bool NullWorkspaceFacade::hasGradingPolicy(const QString &) const
{
    return false;
}

GradeSimulation NullWorkspaceFacade::simulateGrade(const QString &, double, double) const
{
    GradeSimulation simulation;
    simulation.detail = QObject::tr("No workspace is open.");
    return simulation;
}

QList<GradeSensitivityView> NullWorkspaceFacade::gradeSensitivity(const QString &) const
{
    return {};
}

PreparationPlanView NullWorkspaceFacade::preparationPlan(int) const
{
    PreparationPlanView plan;
    plan.status = QObject::tr("No workspace is open.");
    return plan;
}

QString NullWorkspaceFacade::updateScenarioChange(const QString &, int, const QString &)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::addScenarioChange(const QString &, const QString &, const QString &, const QString &,
                                               const QString &)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::resetScenario(const QString &)
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QString NullWorkspaceFacade::exportScenarioReport(const QString &, const QString &) const
{
    return QObject::tr("Scenarios are not available without a workspace.");
}

QList<DecisionAlternativeView> NullWorkspaceFacade::decisionAlternatives() const
{
    return {};
}

QList<BenefitModelView> NullWorkspaceFacade::benefitModels() const
{
    return {};
}

QString NullWorkspaceFacade::saveBenefitModel(const QString &, const QString &, const QString &, const QString &)
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::removeBenefitModel(const QString &)
{
    return QObject::tr("No workspace is open.");
}

MarginalBenefitCurve NullWorkspaceFacade::marginalBenefitCurve(const QString &, const QString &, int) const
{
    MarginalBenefitCurve curve;
    curve.basis = QObject::tr("No workspace is open.");
    return curve;
}

bool NullWorkspaceFacade::canUndo() const
{
    return false;
}

bool NullWorkspaceFacade::canRedo() const
{
    return false;
}

QString NullWorkspaceFacade::undoLabel() const
{
    return {};
}

QString NullWorkspaceFacade::redoLabel() const
{
    return {};
}

QString NullWorkspaceFacade::undo()
{
    return QObject::tr("No workspace is open.");
}

QString NullWorkspaceFacade::redo()
{
    return QObject::tr("No workspace is open.");
}

} // namespace equilorien::desktop
