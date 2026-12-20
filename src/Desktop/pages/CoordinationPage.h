#pragma once

#include "widgets/CommonWidgets.h"

class QLabel;
class QListWidget;
class QPushButton;
class QComboBox;
class QDateEdit;
class QLineEdit;
class QSpinBox;

namespace equilorien::desktop {

class AvailabilityGrid;
class DataTable;

class CoordinationPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit CoordinationPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

private:
    void findMeeting();
    void addMeetingToCalendar();

    AvailabilityGrid *m_availability = nullptr;
    DataTable *m_participants = nullptr;
    DataTable *m_meetings = nullptr;
    DataTable *m_allocation = nullptr;
    DataTable *m_tutoring = nullptr;
    QListWidget *m_records = nullptr;
    QLabel *m_fairness = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_addParticipant = nullptr;
    QPushButton *m_importAvailability = nullptr;
    QPushButton *m_importTimetable = nullptr;

    QLineEdit *m_meetingTitle = nullptr;
    QComboBox *m_meetingDuration = nullptr;
    QComboBox *m_meetingMode = nullptr;
    QSpinBox *m_meetingQuorum = nullptr;
    QDateEdit *m_meetingFrom = nullptr;
    QDateEdit *m_meetingTo = nullptr;
    QPushButton *m_findMeeting = nullptr;
    QPushButton *m_addMeeting = nullptr;
    QLabel *m_meetingExplanation = nullptr;
};

} // namespace equilorien::desktop
