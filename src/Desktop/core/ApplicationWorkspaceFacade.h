#pragma once

#include "core/WorkspaceFacade.h"

#include <memory>

namespace equilorien::application {
class Workspace;
}

namespace equilorien::desktop {

// Connects the Qt presentation layer to a real SQLite-backed workspace.
// Read-only by contract: when a query fails the facade returns no data rather
// than invented data, and mutations report the actual error.
class ApplicationWorkspaceFacade final : public WorkspaceFacade {
public:
    ApplicationWorkspaceFacade();
    ~ApplicationWorkspaceFacade() override;
    ApplicationWorkspaceFacade(const ApplicationWorkspaceFacade &) = delete;
    ApplicationWorkspaceFacade &operator=(const ApplicationWorkspaceFacade &) = delete;

    // Opens an existing Equilorien database or creates a new one at `path`.
    // Returns an empty string on success.
    QString openOrCreate(const QString &path);
    bool hasWorkspace() const;

    WorkspaceStatus status() const override;
    bool canEdit() const override;
    QList<ScheduleEntry> schedule(const QDate &from, const QDate &to) const override;
    QList<ResponsibilitySummary> responsibilities() const override;
    QList<CourseSummary> courses() const override;
    QList<DecisionSummary> decisions() const override;
    QList<ScenarioSummary> scenarios() const override;
    QList<CoordinationSummary> coordination() const override;
    QList<InsightSummary> insights() const override;
    QList<AssessmentSummary> assessments() const override;
    QString createResponsibility(
        const QString &title,
        const QString &category,
        const QString &status,
        const QDate &dueDate,
        const QString &notes,
        int importance = 0,
        int urgency = 0,
        int estimatedMinutes = 0) override;
    QString updateResponsibility(const QString &id, const QString &status, const QString &category) override;
    QList<ScenarioChangeView> scenarioChanges(const QString &scenarioId) const override;
    QString createScenario(const QString &name) override;
    QString duplicateScenario(const QString &id) override;
    QString renameScenario(const QString &id, const QString &name) override;
    QString discardScenario(const QString &id) override;
    QString validateScenarioApply(const QString &id, QList<ScenarioChangeView> *changes) override;
    QString applyScenario(const QString &id) override;
    QString addParticipant(const QString &name, const QString &timeZone) override;
    QString importAvailabilityFromText(const QString &participantId, const QString &text) override;
    QString acceptCalibration(const QString &id) override;
    QString rejectCalibration(const QString &id) override;
    QString modifyCalibration(const QString &id, double multiplier) override;
    QString resetCalibration(const QString &id) override;
    QString openWorkspace(const QString &path) override;
    QList<WorkspaceFacade::BackupEntry> backups() const override;
    QString createBackup() override;
    QString restoreBackupTo(const QString &backupPath, const QString &targetPath) override;
    bool hasActiveSession() const override;
    QDateTime activeSessionStartedAt() const override;
    QString startSession(const QString &entryId) override;
    QString finishActiveSession(double progressFraction = 0.0) override;
    QString deferEntry(const QString &entryId) override;
    QStringList deferredEntries(const QDate &date) const override;
    QVector<QVector<int>> availabilityHeatmap(const QDate &weekStart) const override;

private:
    std::unique_ptr<application::Workspace> m_workspace;
    QString m_activeSessionId;
    QDateTime m_activeSessionStartedAt;
};

} // namespace equilorien::desktop
