#pragma once

#include <QWidget>

class QLabel;
class QListWidget;
class QPushButton;

namespace equilorien::desktop {

class BarChart;
class WorkspaceFacade;

// Planned allocations and recorded sessions side by side. Every action is
// backed by the facade; a button that cannot work is disabled with a tooltip
// that says why.
class SessionPanel : public QWidget {
    Q_OBJECT
public:
    explicit SessionPanel(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh();

signals:
    void changed();

private:
    void updateActions();
    void report(const QString &error);
    void startSelected();
    void pauseRunning();
    void extendSelected();
    void editDuration();
    void splitSelected();
    void moveSelected();
    void lockSelected();
    void editRecorded();
    void revisePlan();

    WorkspaceFacade *m_facade = nullptr;
    QListWidget *m_planned = nullptr;
    QListWidget *m_actual = nullptr;
    QLabel *m_plannedEmpty = nullptr;
    QLabel *m_actualEmpty = nullptr;
    QLabel *m_status = nullptr;
    BarChart *m_accuracy = nullptr;
    QPushButton *m_start = nullptr;
    QPushButton *m_pause = nullptr;
    QPushButton *m_extend = nullptr;
    QPushButton *m_editDuration = nullptr;
    QPushButton *m_split = nullptr;
    QPushButton *m_move = nullptr;
    QPushButton *m_lock = nullptr;
    QPushButton *m_recorded = nullptr;
    QPushButton *m_revise = nullptr;
};

} // namespace equilorien::desktop
