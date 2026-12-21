#pragma once

#include "widgets/CommonWidgets.h"

class QLabel;
class QListWidget;
class QPushButton;
class QComboBox;
class QCheckBox;
class QDateEdit;
class QLineEdit;
class QSpinBox;
class QTimeEdit;

namespace equilorien::desktop {

class AvailabilityGrid;
class DataTable;

class CoordinationPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit CoordinationPage(WorkspaceFacade* facade, QWidget* parent = nullptr);

    void refresh() override;

private:
    void findMeeting();
    void addMeetingToCalendar();
    void addParticipantSkill();
    void addParticipantRole();
    void addParticipantCommitment();
    void setTutoringPreference();
    void addStudentRequest();
    void removeStudentRequest();
    void findTutoringMatches();
    void applyTutoringMatch();
    void cancelTutoringAssignment();
    void rescheduleTutoringAssignment();
    void reassignTutoring();
    void formClubGroups();
    void applyClubGroups();
    void addResource();
    void addResourceWindow();
    void addRoomRequest();
    void removeRoomRequest();
    void allocateRooms();
    void bookRooms();
    [[nodiscard]] QString selectedParticipantId() const;

    AvailabilityGrid* m_availability = nullptr;
    DataTable* m_participants = nullptr;
    DataTable* m_meetings = nullptr;
    DataTable* m_requests = nullptr;
    DataTable* m_matches = nullptr;
    DataTable* m_assignments = nullptr;
    DataTable* m_groups = nullptr;
    DataTable* m_resources = nullptr;
    DataTable* m_roomRequests = nullptr;
    DataTable* m_roomOptions = nullptr;
    QListWidget* m_records = nullptr;
    QLabel* m_fairness = nullptr;
    QLabel* m_conflicts = nullptr;
    QLabel* m_groupWarnings = nullptr;
    QLabel* m_roomExplanation = nullptr;
    QLabel* m_error = nullptr;
    QPushButton* m_addParticipant = nullptr;
    QPushButton* m_importAvailability = nullptr;
    QPushButton* m_importTimetable = nullptr;
    QPushButton* m_exportRequest = nullptr;
    QPushButton* m_exportForm = nullptr;
    QPushButton* m_importResponse = nullptr;
    QDateEdit* m_shareFrom = nullptr;
    QDateEdit* m_shareTo = nullptr;
    QPushButton* m_addSkill = nullptr;
    QPushButton* m_addRole = nullptr;
    QPushButton* m_addCommitment = nullptr;
    QPushButton* m_editPreference = nullptr;

    QLineEdit* m_meetingTitle = nullptr;
    QComboBox* m_meetingDuration = nullptr;
    QComboBox* m_meetingMode = nullptr;
    QSpinBox* m_meetingQuorum = nullptr;
    QDateEdit* m_meetingFrom = nullptr;
    QDateEdit* m_meetingTo = nullptr;
    QPushButton* m_findMeeting = nullptr;
    QPushButton* m_addMeeting = nullptr;
    QLabel* m_meetingExplanation = nullptr;

    QDateEdit* m_tutoringFrom = nullptr;
    QDateEdit* m_tutoringTo = nullptr;
    QComboBox* m_tutoringGranularity = nullptr;
    QPushButton* m_findTutoring = nullptr;
    QPushButton* m_applyTutoring = nullptr;
    QPushButton* m_cancelTutoring = nullptr;
    QPushButton* m_rescheduleTutoring = nullptr;
    QPushButton* m_reassignTutoring = nullptr;
    QLabel* m_tutoringExplanation = nullptr;

    QSpinBox* m_groupMin = nullptr;
    QSpinBox* m_groupPreferred = nullptr;
    QSpinBox* m_groupMax = nullptr;
    QCheckBox* m_groupLeaderRequired = nullptr;
    QCheckBox* m_groupSharedAvailability = nullptr;
    QLineEdit* m_groupLeaderSkills = nullptr;
    QDateEdit* m_groupFrom = nullptr;
    QDateEdit* m_groupTo = nullptr;
    QPushButton* m_formGroups = nullptr;
    QPushButton* m_applyGroups = nullptr;

    QPushButton* m_addResource = nullptr;
    QPushButton* m_addResourceWindow = nullptr;
    QPushButton* m_addRoomRequest = nullptr;
    QPushButton* m_removeRoomRequest = nullptr;
    QPushButton* m_allocateRooms = nullptr;
    QPushButton* m_bookRooms = nullptr;
};

} // namespace equilorien::desktop
