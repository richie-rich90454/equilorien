#pragma once

#include <QWidget>

class QComboBox;
class QDateTimeEdit;
class QLabel;
class QListWidget;
class QPushButton;

namespace equilorien::desktop {

class WorkspaceFacade;

// In-app reminder list backed by the workspace reminders table. Delivery stops
// when the application exits; there is no background daemon.
class ReminderPanel : public QWidget {
    Q_OBJECT
public:
    explicit ReminderPanel(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh();

signals:
    void openResponsibility(const QString &responsibilityId);
    void changed();

private:
    void updateActions();
    void report(const QString &message);
    void addReminder();
    void snoozeSelected();
    void completeSelected();
    void toggleMute();

    WorkspaceFacade *m_facade = nullptr;
    QListWidget *m_list = nullptr;
    QLabel *m_empty = nullptr;
    QLabel *m_status = nullptr;
    QComboBox *m_responsibility = nullptr;
    QDateTimeEdit *m_when = nullptr;
    QPushButton *m_add = nullptr;
    QPushButton *m_snooze = nullptr;
    QPushButton *m_complete = nullptr;
    QPushButton *m_open = nullptr;
    QPushButton *m_mute = nullptr;
};

} // namespace equilorien::desktop
