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

} // namespace equilorien::desktop
