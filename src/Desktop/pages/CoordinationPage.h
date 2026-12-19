#pragma once

#include "widgets/CommonWidgets.h"

class QLabel;
class QListWidget;
class QPushButton;

namespace equilorien::desktop {

class AvailabilityGrid;
class DataTable;

class CoordinationPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit CoordinationPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

private:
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
};

} // namespace equilorien::desktop
