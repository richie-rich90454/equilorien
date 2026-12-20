#pragma once

#include <QWidget>

class QComboBox;
class QDateTimeEdit;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;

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
    void updateFollowUpActions();
    void report(const QString &message);
    void addReminder();
    void snoozeSelected();
    void completeSelected();
    void toggleMute();
    void addFollowUp();
    void acknowledgeSelected();
    void dismissSelected();
    void completeSelectedFollowUp();
    void rescheduleSelected();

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

    QListWidget *m_followUpList = nullptr;
    QLabel *m_followUpEmpty = nullptr;
    QPushButton *m_acknowledge = nullptr;
    QPushButton *m_dismiss = nullptr;
    QPushButton *m_completeFollowUp = nullptr;
    QPushButton *m_reschedule = nullptr;
    QComboBox *m_followResponsibility = nullptr;
    QDateTimeEdit *m_followWhen = nullptr;
    QComboBox *m_followRecurrence = nullptr;
    QSpinBox *m_followInterval = nullptr;
    QPushButton *m_addFollowUp = nullptr;
};

} // namespace equilorien::desktop
