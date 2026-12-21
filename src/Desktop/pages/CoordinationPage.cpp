#include "pages/CoordinationPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableView>
#include <QTimeEdit>
#include <QVBoxLayout>

#include "widgets/AvailabilityGrid.h"
#ifdef EQUILORIEN_HAS_INTEROP
#include "widgets/TimetableImportDialog.h"
#include <QDialog>
#endif

namespace equilorien::desktop {
namespace {

QLabel* note(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageSubtitle"));
    label->setWordWrap(true);
    return label;
}

QWidget* tabPage(QWidget* parent, const QList<QWidget*>& widgets, int stretchIndex = 0)
{
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    for (int i = 0; i < widgets.size(); ++i) {
        layout->addWidget(widgets.at(i), i == stretchIndex ? 1 : 0);
    }
    return page;
}

QWidget* buttonRow(QWidget* parent, const QList<QWidget*>& buttons)
{
    auto* container = new QWidget(parent);
    auto* row = new QHBoxLayout(container);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    for (QWidget* button : buttons) {
        row->addWidget(button);
    }
    row->addStretch(1);
    return container;
}

QStandardItem* readOnly(const QString& text)
{
    auto* item = new QStandardItem(text);
    item->setEditable(false);
    return item;
}

void applyReadOnly(QList<QStandardItem*>& row)
{
    for (QStandardItem* item : row) {
        item->setEditable(false);
    }
}

QString firstColumnData(DataTable* table)
{
    const QModelIndex current = table->view()->currentIndex();
    if (!current.isValid()) {
        return {};
    }
    QStandardItem* item = table->model()->item(table->currentSourceRow(), 0);
    return item == nullptr ? QString() : item->data(Qt::UserRole).toString();
}

// One small dialog for a date-time range, used for resource availability.
bool askDateTimeRange(QWidget* parent, const QString& title, QDateTime* from, QDateTime* to)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto* layout = new QFormLayout(&dialog);
    auto* fromEdit = new QDateTimeEdit(QDateTime::currentDateTime(), &dialog);
    fromEdit->setCalendarPopup(true);
    auto* toEdit = new QDateTimeEdit(QDateTime::currentDateTime().addSecs(3600), &dialog);
    toEdit->setCalendarPopup(true);
    layout->addRow(QObject::tr("From"), fromEdit);
    layout->addRow(QObject::tr("To"), toEdit);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    *from = fromEdit->dateTime();
    *to = toEdit->dateTime();
    return true;
}

} // namespace

CoordinationPage::CoordinationPage(WorkspaceFacade* facade, QWidget* parent) : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    layout->addWidget(new PageHeader(tr("Coordination"),
                                     tr("Shared availability, meetings, group allocation and tutor matching."), this));
    layout->addWidget(new Banner(
        tr("Coordination uses recorded availability and explicit allocations. Empty panels mean no data, not a guess."),
        Banner::Tone::Info, this));

    auto* toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);
    m_addParticipant = new QPushButton(tr("Add participant"), this);
    m_addParticipant->setProperty("primary", true);
    m_importAvailability = new QPushButton(tr("Import availability text"), this);
    toolbar->addWidget(m_addParticipant);
    toolbar->addWidget(m_importAvailability);
#ifdef EQUILORIEN_HAS_INTEROP
    m_importTimetable = new QPushButton(tr("From timetable image..."), this);
    toolbar->addWidget(m_importTimetable);
#endif
    toolbar->addStretch(1);
    layout->addLayout(toolbar);
    m_error = note(QString(), this);
    m_error->setVisible(false);
    layout->addWidget(m_error);

    auto* tabs = new QTabWidget(this);

    // --- Participants ------------------------------------------------------
    m_participants = new DataTable({tr("Name"), tr("Role"), tr("Skills"), tr("Commitments"), tr("Max sessions")},
                                   tr("No participants yet."), this);
    m_addSkill = new QPushButton(tr("Add skill..."), this);
    m_addRole = new QPushButton(tr("Add role..."), this);
    m_addCommitment = new QPushButton(tr("Add commitment..."), this);
    m_editPreference = new QPushButton(tr("Tutoring preference..."), this);
    tabs->addTab(
        tabPage(this, {m_participants, buttonRow(this, {m_addSkill, m_addRole, m_addCommitment, m_editPreference})}, 0),
        tr("Participants"));

    // --- Availability ------------------------------------------------------
    m_availability = new AvailabilityGrid(this);
    tabs->addTab(tabPage(this,
                         {note(tr("Darker cells mean more shared availability. Unknown cells stay neutral."), this),
                          m_availability},
                         1),
                 tr("Availability"));

    // --- Availability sharing (§80) ---------------------------------------
    auto* shareRange = new QWidget(this);
    auto* shareRangeLayout = new QHBoxLayout(shareRange);
    shareRangeLayout->setContentsMargins(0, 0, 0, 0);
    shareRangeLayout->setSpacing(8);
    m_shareFrom = new QDateEdit(QDate::currentDate(), shareRange);
    m_shareFrom->setCalendarPopup(true);
    m_shareFrom->setAccessibleName(tr("Request range from"));
    m_shareTo = new QDateEdit(QDate::currentDate().addDays(14), shareRange);
    m_shareTo->setCalendarPopup(true);
    m_shareTo->setAccessibleName(tr("Request range until"));
    m_exportRequest = new QPushButton(tr("Save request package..."), shareRange);
    m_exportForm = new QPushButton(tr("Save offline form..."), shareRange);
    m_importResponse = new QPushButton(tr("Import response..."), shareRange);
    shareRangeLayout->addWidget(new QLabel(tr("From"), shareRange));
    shareRangeLayout->addWidget(m_shareFrom);
    shareRangeLayout->addWidget(new QLabel(tr("To"), shareRange));
    shareRangeLayout->addWidget(m_shareTo);
    shareRangeLayout->addWidget(m_exportRequest);
    shareRangeLayout->addWidget(m_exportForm);
    shareRangeLayout->addWidget(m_importResponse);
    shareRangeLayout->addStretch(1);
    tabs->addTab(
        tabPage(this,
                 {shareRange,
                  note(tr("Both files are written locally. A participant needs no account and no network: "
                          "the offline form opens in a browser and exports the response package."),
                       this)},
                 0),
        tr("Sharing"));

    // --- Meetings ----------------------------------------------------------
    auto* meetingControls = new QWidget(this);
    auto* meetingControlsLayout = new QHBoxLayout(meetingControls);
    meetingControlsLayout->setContentsMargins(0, 0, 0, 0);
    meetingControlsLayout->setSpacing(8);
    m_meetingTitle = new QLineEdit(tr("Meeting"), meetingControls);
    m_meetingTitle->setAccessibleName(tr("Meeting title"));
    m_meetingDuration = new QComboBox(meetingControls);
    m_meetingDuration->setAccessibleName(tr("Meeting duration"));
    for (const int minutes : {30, 45, 60, 90, 120}) {
        m_meetingDuration->addItem(tr("%1 minutes").arg(minutes), minutes);
    }
    m_meetingDuration->setCurrentIndex(2);
    m_meetingMode = new QComboBox(meetingControls);
    m_meetingMode->setAccessibleName(tr("Scheduling mode"));
    m_meetingMode->addItem(tr("All required"), QStringLiteral("full"));
    m_meetingMode->addItem(tr("Quorum"), QStringLiteral("quorum"));
    m_meetingMode->addItem(tr("Least disruptive"), QStringLiteral("least-disruptive"));
    m_meetingMode->addItem(tr("Fair"), QStringLiteral("fair"));
    m_meetingMode->addItem(tr("Urgent"), QStringLiteral("urgent"));
    m_meetingQuorum = new QSpinBox(meetingControls);
    m_meetingQuorum->setRange(0, 99);
    m_meetingQuorum->setSpecialValueText(tr("All"));
    m_meetingQuorum->setAccessibleName(tr("Minimum participants"));
    m_meetingFrom = new QDateEdit(QDate::currentDate(), meetingControls);
    m_meetingFrom->setCalendarPopup(true);
    m_meetingFrom->setAccessibleName(tr("Search from"));
    m_meetingTo = new QDateEdit(QDate::currentDate().addDays(7), meetingControls);
    m_meetingTo->setCalendarPopup(true);
    m_meetingTo->setAccessibleName(tr("Search until"));
    m_findMeeting = new QPushButton(tr("Find times"), meetingControls);
    m_findMeeting->setProperty("primary", true);
    m_addMeeting = new QPushButton(tr("Add to calendar"), meetingControls);
    m_addMeeting->setEnabled(false);
    meetingControlsLayout->addWidget(m_meetingTitle, 2);
    meetingControlsLayout->addWidget(m_meetingDuration);
    meetingControlsLayout->addWidget(m_meetingMode);
    meetingControlsLayout->addWidget(m_meetingQuorum);
    meetingControlsLayout->addWidget(m_meetingFrom);
    meetingControlsLayout->addWidget(m_meetingTo);
    meetingControlsLayout->addWidget(m_findMeeting);
    meetingControlsLayout->addWidget(m_addMeeting);

    m_meetings = new DataTable({tr("Option"), tr("Time"), tr("Attendees"), tr("Conflicts")},
                               tr("No meeting options yet. Select participants and find times."), this);
    m_meetingExplanation =
        note(tr("Meeting search uses stored availability only. Unknown availability is never treated as free."), this);
    tabs->addTab(tabPage(this, {meetingControls, m_meetings, m_meetingExplanation}, 1), tr("Meetings"));

    // --- Tutor matching ----------------------------------------------------
    m_requests = new DataTable({tr("Student"), tr("Subject"), tr("Preferred"), tr("Minimum"), tr("Status")},
                               tr("No student requests yet."), this);
    auto* addRequest = new QPushButton(tr("Add request..."), this);
    auto* removeRequest = new QPushButton(tr("Remove request"), this);
    m_findTutoring = new QPushButton(tr("Find matches"), this);
    m_findTutoring->setProperty("primary", true);
    m_applyTutoring = new QPushButton(tr("Apply match"), this);
    m_cancelTutoring = new QPushButton(tr("Cancel assignment"), this);
    m_rescheduleTutoring = new QPushButton(tr("Reschedule options"), this);
    m_reassignTutoring = new QPushButton(tr("Apply reschedule"), this);
    m_tutoringFrom = new QDateEdit(QDate::currentDate(), this);
    m_tutoringFrom->setCalendarPopup(true);
    m_tutoringTo = new QDateEdit(QDate::currentDate().addDays(7), this);
    m_tutoringTo->setCalendarPopup(true);
    m_tutoringGranularity = new QComboBox(this);
    for (const int minutes : {15, 30, 60}) {
        m_tutoringGranularity->addItem(tr("%1 minutes").arg(minutes), minutes);
    }
    m_tutoringGranularity->setCurrentIndex(1);
    auto* tutoringRange = new QWidget(this);
    auto* tutoringRangeLayout = new QHBoxLayout(tutoringRange);
    tutoringRangeLayout->setContentsMargins(0, 0, 0, 0);
    tutoringRangeLayout->addWidget(new QLabel(tr("From"), tutoringRange));
    tutoringRangeLayout->addWidget(m_tutoringFrom);
    tutoringRangeLayout->addWidget(new QLabel(tr("To"), tutoringRange));
    tutoringRangeLayout->addWidget(m_tutoringTo);
    tutoringRangeLayout->addWidget(new QLabel(tr("Granularity"), tutoringRange));
    tutoringRangeLayout->addWidget(m_tutoringGranularity);
    tutoringRangeLayout->addWidget(m_findTutoring);
    tutoringRangeLayout->addStretch(1);
    m_matches = new DataTable({tr("Tutor"), tr("Student"), tr("Subject"), tr("When"), tr("Minutes"), tr("Score"),
                               tr("Reasons"), tr("Alternatives")},
                              tr("No tutor matches yet."), this);
    m_assignments = new DataTable({tr("Tutor"), tr("Student"), tr("Subject"), tr("When"), tr("Minutes"), tr("State")},
                                  tr("No tutoring assignments yet."), this);
    m_tutoringExplanation = note(tr("Tutoring uses stored skills, requests and availability. "
                                    "A missing skill is never assumed."),
                                 this);
    tabs->addTab(
        tabPage(this,
                {m_requests, buttonRow(this, {addRequest, removeRequest}), tutoringRange, m_matches,
                 buttonRow(this, {m_applyTutoring, m_cancelTutoring, m_rescheduleTutoring, m_reassignTutoring}),
                 m_assignments, m_tutoringExplanation},
                3),
        tr("Tutor matching"));

    connect(addRequest, &QPushButton::clicked, this, &CoordinationPage::addStudentRequest);
    connect(removeRequest, &QPushButton::clicked, this, &CoordinationPage::removeStudentRequest);
    connect(m_findTutoring, &QPushButton::clicked, this, &CoordinationPage::findTutoringMatches);
    connect(m_applyTutoring, &QPushButton::clicked, this, &CoordinationPage::applyTutoringMatch);
    connect(m_cancelTutoring, &QPushButton::clicked, this, &CoordinationPage::cancelTutoringAssignment);
    connect(m_rescheduleTutoring, &QPushButton::clicked, this, &CoordinationPage::rescheduleTutoringAssignment);
    connect(m_reassignTutoring, &QPushButton::clicked, this, &CoordinationPage::reassignTutoring);
    connect(m_assignments->view()->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        const bool selected = m_assignments->view()->currentIndex().isValid() && m_facade->canEdit();
        m_cancelTutoring->setEnabled(selected);
        m_rescheduleTutoring->setEnabled(selected);
    });

    // --- Club groups -------------------------------------------------------
    auto* groupControls = new QWidget(this);
    auto* groupLayout = new QHBoxLayout(groupControls);
    groupLayout->setContentsMargins(0, 0, 0, 0);
    groupLayout->setSpacing(8);
    m_groupMin = new QSpinBox(groupControls);
    m_groupMin->setRange(1, 200);
    m_groupMin->setValue(3);
    m_groupPreferred = new QSpinBox(groupControls);
    m_groupPreferred->setRange(1, 200);
    m_groupPreferred->setValue(4);
    m_groupMax = new QSpinBox(groupControls);
    m_groupMax->setRange(1, 200);
    m_groupMax->setValue(5);
    m_groupLeaderRequired = new QCheckBox(tr("Leader required"), groupControls);
    m_groupLeaderRequired->setChecked(true);
    m_groupSharedAvailability = new QCheckBox(tr("Shared availability"), groupControls);
    m_groupSharedAvailability->setChecked(true);
    m_groupLeaderSkills = new QLineEdit(groupControls);
    m_groupLeaderSkills->setPlaceholderText(tr("Leader skills, comma separated"));
    m_groupFrom = new QDateEdit(QDate::currentDate(), groupControls);
    m_groupFrom->setCalendarPopup(true);
    m_groupTo = new QDateEdit(QDate::currentDate().addDays(7), groupControls);
    m_groupTo->setCalendarPopup(true);
    m_formGroups = new QPushButton(tr("Form groups"), groupControls);
    m_formGroups->setProperty("primary", true);
    m_applyGroups = new QPushButton(tr("Apply groups"), groupControls);
    groupLayout->addWidget(new QLabel(tr("Min"), groupControls));
    groupLayout->addWidget(m_groupMin);
    groupLayout->addWidget(new QLabel(tr("Preferred"), groupControls));
    groupLayout->addWidget(m_groupPreferred);
    groupLayout->addWidget(new QLabel(tr("Max"), groupControls));
    groupLayout->addWidget(m_groupMax);
    groupLayout->addWidget(m_groupLeaderRequired);
    groupLayout->addWidget(m_groupSharedAvailability);
    groupLayout->addWidget(m_groupLeaderSkills, 1);
    groupLayout->addWidget(m_groupFrom);
    groupLayout->addWidget(m_groupTo);
    groupLayout->addWidget(m_formGroups);
    groupLayout->addWidget(m_applyGroups);

    m_groups = new DataTable({tr("Group"), tr("Members"), tr("Leader"), tr("Preserved"), tr("Explanation")},
                             tr("No group proposals yet."), this);
    m_groupWarnings = note(QString(), this);
    tabs->addTab(tabPage(this, {groupControls, m_groups, m_groupWarnings}, 1), tr("Club groups"));

    connect(m_formGroups, &QPushButton::clicked, this, &CoordinationPage::formClubGroups);
    connect(m_applyGroups, &QPushButton::clicked, this, &CoordinationPage::applyClubGroups);

    // --- Rooms and resources ----------------------------------------------
    m_resources = new DataTable({tr("Name"), tr("Kind"), tr("Capacity"), tr("Location"), tr("Features"), tr("Setup"),
                                 tr("Windows"), tr("Bookings")},
                                tr("No rooms or resources yet."), this);
    m_addResource = new QPushButton(tr("Add room..."), this);
    m_addResourceWindow = new QPushButton(tr("Add availability..."), this);
    m_roomRequests = new DataTable({tr("Start"), tr("Minutes"), tr("Attendees"), tr("Features"), tr("Location")},
                                   tr("No room requests yet."), this);
    m_addRoomRequest = new QPushButton(tr("Add request..."), this);
    m_removeRoomRequest = new QPushButton(tr("Remove request"), this);
    m_allocateRooms = new QPushButton(tr("Allocate rooms"), this);
    m_allocateRooms->setProperty("primary", true);
    m_bookRooms = new QPushButton(tr("Book selected"), this);
    m_roomOptions =
        new DataTable({tr("Room"), tr("Reserved"), tr("Minutes"), tr("Reasons")}, tr("No room allocation yet."), this);
    m_roomExplanation = note(QString(), this);
    tabs->addTab(tabPage(this,
                         {m_resources, buttonRow(this, {m_addResource, m_addResourceWindow}), m_roomRequests,
                          buttonRow(this, {m_addRoomRequest, m_removeRoomRequest, m_allocateRooms, m_bookRooms}),
                          m_roomOptions, m_roomExplanation},
                         2),
                 tr("Rooms"));

    connect(m_addResource, &QPushButton::clicked, this, &CoordinationPage::addResource);
    connect(m_addResourceWindow, &QPushButton::clicked, this, &CoordinationPage::addResourceWindow);
    connect(m_addRoomRequest, &QPushButton::clicked, this, &CoordinationPage::addRoomRequest);
    connect(m_removeRoomRequest, &QPushButton::clicked, this, &CoordinationPage::removeRoomRequest);
    connect(m_allocateRooms, &QPushButton::clicked, this, &CoordinationPage::allocateRooms);
    connect(m_bookRooms, &QPushButton::clicked, this, &CoordinationPage::bookRooms);

    // --- Fairness and conflicts -------------------------------------------
    m_fairness = note(tr("Open a workspace to see fairness notes."), this);
    m_conflicts = note(QString(), this);
    m_records = new QListWidget(this);
    m_records->setSelectionMode(QAbstractItemView::NoSelection);
    m_records->setFocusPolicy(Qt::NoFocus);
    tabs->addTab(tabPage(this, {m_fairness, m_conflicts, m_records}, 2), tr("Fairness"));

    layout->addWidget(tabs, 1);

    auto showError = [this](const QString& message) {
        m_error->setText(message);
        m_error->setVisible(!message.isEmpty());
    };

    connect(m_addParticipant, &QPushButton::clicked, this, [this, showError] {
        bool ok = false;
        const QString name =
            QInputDialog::getText(this, tr("Add participant"), tr("Name"), QLineEdit::Normal, QString(), &ok);
        if (!ok || name.trimmed().isEmpty()) {
            return;
        }
        const QString timeZone = QInputDialog::getText(this, tr("Add participant"), tr("Time zone"), QLineEdit::Normal,
                                                       QStringLiteral("UTC"), &ok);
        if (!ok) {
            return;
        }
        if (const QString error = m_facade->addParticipant(name, timeZone); !error.isEmpty()) {
            showError(error);
            return;
        }
        showError(QString());
        refresh();
    });
    connect(m_importAvailability, &QPushButton::clicked, this, [this, showError] {
        const QString participantId = selectedParticipantId();
        if (participantId.isEmpty()) {
            showError(tr("Select a participant first."));
            return;
        }
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(
            this, tr("Import availability"), tr("Paste availability, for example \"Monday: 16:00-18:00 available\"."),
            QString(), &ok);
        if (!ok || text.trimmed().isEmpty()) {
            return;
        }
        if (const QString error = m_facade->importAvailabilityFromText(participantId, text); !error.isEmpty()) {
            showError(error);
            return;
        }
        showError(QString());
        refresh();
    });
    connect(m_exportRequest, &QPushButton::clicked, this, [this, showError] {
        const QString participantId = selectedParticipantId();
        if (participantId.isEmpty()) {
            showError(tr("Select a participant first."));
            return;
        }
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Save availability request"), QStringLiteral("availability-request.json"),
            tr("Availability package (*.json)"));
        if (path.isEmpty()) {
            return;
        }
        showError(m_facade->exportAvailabilityRequest(participantId, m_shareFrom->date(), m_shareTo->date(),
                                                      path));
    });
    connect(m_exportForm, &QPushButton::clicked, this, [this, showError] {
        const QString participantId = selectedParticipantId();
        if (participantId.isEmpty()) {
            showError(tr("Select a participant first."));
            return;
        }
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Save offline availability form"), QStringLiteral("availability-form.html"),
            tr("HTML form (*.html)"));
        if (path.isEmpty()) {
            return;
        }
        showError(m_facade->exportAvailabilityForm(participantId, m_shareFrom->date(), m_shareTo->date(), path));
    });
    connect(m_importResponse, &QPushButton::clicked, this, [this, showError] {
        const QString participantId = selectedParticipantId();
        if (participantId.isEmpty()) {
            showError(tr("Select a participant first."));
            return;
        }
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Import availability response"), QString(), tr("Availability package (*.json)"));
        if (path.isEmpty()) {
            return;
        }
        const QString error = m_facade->importAvailabilityPackage(participantId, path);
        showError(error);
        if (error.isEmpty()) {
            refresh();
        }
    });
    connect(m_participants->view()->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        const bool selected = m_participants->view()->currentIndex().isValid() && m_facade->canEdit();
        m_importAvailability->setEnabled(selected);
        m_exportRequest->setEnabled(selected);
        m_exportForm->setEnabled(selected);
        m_importResponse->setEnabled(selected);
        m_addSkill->setEnabled(selected);
        m_addRole->setEnabled(selected);
        m_addCommitment->setEnabled(selected);
        m_editPreference->setEnabled(selected);
#ifdef EQUILORIEN_HAS_INTEROP
        m_importTimetable->setEnabled(selected);
#endif
    });
    connect(m_addSkill, &QPushButton::clicked, this, &CoordinationPage::addParticipantSkill);
    connect(m_addRole, &QPushButton::clicked, this, &CoordinationPage::addParticipantRole);
    connect(m_addCommitment, &QPushButton::clicked, this, &CoordinationPage::addParticipantCommitment);
    connect(m_editPreference, &QPushButton::clicked, this, &CoordinationPage::setTutoringPreference);

    connect(m_findMeeting, &QPushButton::clicked, this, &CoordinationPage::findMeeting);
    connect(m_addMeeting, &QPushButton::clicked, this, &CoordinationPage::addMeetingToCalendar);
    connect(m_meetings->view()->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this] { m_addMeeting->setEnabled(m_facade->canEdit() && m_meetings->view()->currentIndex().isValid()); });
#ifdef EQUILORIEN_HAS_INTEROP
    connect(m_importTimetable, &QPushButton::clicked, this, [this, showError] {
        const QString participantId = selectedParticipantId();
        if (participantId.isEmpty()) {
            showError(tr("Select a participant first."));
            return;
        }
        TimetableImportDialog dialog(this);
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        const QString text = dialog.confirmedCommitments().join(QLatin1Char('\n'));
        if (text.isEmpty()) {
            return;
        }
        if (const QString error = m_facade->importAvailabilityFromText(participantId, text); !error.isEmpty()) {
            showError(error);
            return;
        }
        showError(QString());
        refresh();
    });
#endif

    m_addParticipant->setEnabled(m_facade->canEdit());
    m_importAvailability->setEnabled(false);
    for (QPushButton* button :
         {m_exportRequest, m_exportForm, m_importResponse, m_addSkill, m_addRole, m_addCommitment,
          m_editPreference, m_applyTutoring, m_cancelTutoring, m_rescheduleTutoring, m_reassignTutoring,
          m_applyGroups, m_bookRooms}) {
        button->setEnabled(false);
    }

    refresh();
}

QString CoordinationPage::selectedParticipantId() const { return firstColumnData(m_participants); }

void CoordinationPage::refresh()
{
    m_records->clear();
    for (const CoordinationSummary& item : m_facade->coordination()) {
        m_records->addItem(item.detail.isEmpty() ? item.title : tr("%1 - %2").arg(item.title, item.detail));
    }

    m_participants->clear();
    for (const ParticipantProfileView& profile : m_facade->participantProfiles()) {
        auto* name = new QStandardItem(profile.name);
        name->setData(profile.id, Qt::UserRole);
        QList<QStandardItem*> row;
        row << name << readOnly(profile.roles.isEmpty() ? notAvailable() : profile.roles)
            << readOnly(profile.skills.isEmpty() ? notAvailable() : profile.skills)
            << readOnly(profile.commitments.isEmpty() ? notAvailable() : profile.commitments)
            << readOnly(profile.hasPreference ? QString::number(profile.maxWeeklySessions) : tr("default"));
        applyReadOnly(row);
        m_participants->model()->appendRow(row);
    }

    m_requests->clear();
    for (const StudentRequestView& request : m_facade->studentRequests()) {
        auto* student = readOnly(request.studentName);
        student->setData(request.id, Qt::UserRole);
        QList<QStandardItem*> row;
        row << student << readOnly(request.subject) << readOnly(tr("%1 min").arg(request.preferredMinutes))
            << readOnly(tr("%1 min").arg(request.minimumMinutes)) << readOnly(request.status);
        applyReadOnly(row);
        m_requests->model()->appendRow(row);
    }

    m_assignments->clear();
    for (const TutoringAssignmentView& assignment : m_facade->tutoringAssignments()) {
        auto* tutor = readOnly(assignment.tutorName);
        tutor->setData(assignment.id, Qt::UserRole);
        QList<QStandardItem*> row;
        row << tutor << readOnly(assignment.studentName)
            << readOnly(assignment.subject.isEmpty() ? notAvailable() : assignment.subject)
            << readOnly(QLocale().toString(assignment.start, QLocale::ShortFormat))
            << readOnly(tr("%1 min").arg(assignment.minutes)) << readOnly(assignment.state);
        applyReadOnly(row);
        m_assignments->model()->appendRow(row);
    }

    m_resources->clear();
    for (const ResourceSummary& resource : m_facade->resources()) {
        auto* name = readOnly(resource.name);
        name->setData(resource.id, Qt::UserRole);
        QList<QStandardItem*> row;
        row << name << readOnly(resource.kind) << readOnly(QString::number(resource.capacity))
            << readOnly(resource.location.isEmpty() ? notAvailable() : resource.location)
            << readOnly(resource.features.isEmpty() ? notAvailable() : resource.features)
            << readOnly(tr("%1 min").arg(resource.setupMinutes))
            << readOnly(QString::number(resource.availabilityWindows)) << readOnly(QString::number(resource.bookings));
        applyReadOnly(row);
        m_resources->model()->appendRow(row);
    }

    m_addParticipant->setEnabled(m_facade->canEdit());
    m_importAvailability->setEnabled(m_facade->canEdit() && m_participants->view()->currentIndex().isValid());
#ifdef EQUILORIEN_HAS_INTEROP
    m_importTimetable->setEnabled(m_facade->canEdit() && m_participants->view()->currentIndex().isValid());
#endif

    if (!m_facade->status().isOpen) {
        m_fairness->setText(tr("Open a workspace to see fairness notes."));
        m_error->setVisible(false);
    } else if (m_records->count() == 0) {
        m_fairness->setText(tr("No fairness notes yet. They appear once participants and allocations exist."));
    } else {
        m_fairness->setText(tr(
            "Coordination notes from the workspace are listed below. Allocation fairness is a model-based estimate."));
    }

    if (m_facade->status().isOpen) {
        const QList<CoordinationSummary> fairness = m_facade->coordinationFairness();
        if (fairness.isEmpty()) {
            m_fairness->setText(tr("No declared burden has been recorded yet."));
        } else {
            QStringList lines;
            for (const CoordinationSummary& entry : fairness) {
                lines << tr("%1: %2").arg(entry.title, entry.detail);
            }
            m_fairness->setText(lines.join(QLatin1Char('\n')));
        }
    }

    const QStringList conflicts = m_facade->coordinationConflicts();
    m_conflicts->setText(conflicts.isEmpty()
                             ? tr("No stored coordination conflict was detected.")
                             : tr("Stored conflicts:") + QLatin1Char('\n') + conflicts.join(QLatin1Char('\n')));
    m_conflicts->setVisible(m_facade->status().isOpen);

    m_availability->setAvailability(m_facade->availabilityHeatmap(QDate::currentDate()));
    m_findMeeting->setEnabled(m_facade->status().isOpen);
    m_findTutoring->setEnabled(m_facade->status().isOpen);
    m_formGroups->setEnabled(m_facade->status().isOpen);
    m_allocateRooms->setEnabled(m_facade->status().isOpen);
    m_addMeeting->setEnabled(m_facade->canEdit() && m_meetings->view()->currentIndex().isValid());
}

void CoordinationPage::addParticipantSkill()
{
    const QString participantId = selectedParticipantId();
    if (participantId.isEmpty()) {
        return;
    }
    bool ok = false;
    const QString skill =
        QInputDialog::getText(this, tr("Add skill"), tr("Subject or skill"), QLineEdit::Normal, QString(), &ok);
    if (!ok || skill.trimmed().isEmpty()) {
        return;
    }
    const int level = QInputDialog::getInt(this, tr("Add skill"), tr("Proficiency (1-5)"), 3, 1, 5, 1, &ok);
    if (!ok) {
        return;
    }
    const QString error = m_facade->addParticipantSkill(participantId, skill, level);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::addParticipantRole()
{
    const QString participantId = selectedParticipantId();
    if (participantId.isEmpty()) {
        return;
    }
    bool ok = false;
    const QString role = QInputDialog::getText(this, tr("Add role"), tr("Role"), QLineEdit::Normal, QString(), &ok);
    if (!ok || role.trimmed().isEmpty()) {
        return;
    }
    const QString error = m_facade->addParticipantRole(participantId, role);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::addParticipantCommitment()
{
    const QString participantId = selectedParticipantId();
    if (participantId.isEmpty()) {
        return;
    }
    bool ok = false;
    const QString description =
        QInputDialog::getText(this, tr("Add commitment"), tr("Description"), QLineEdit::Normal, QString(), &ok);
    if (!ok) {
        return;
    }
    QStringList weekdays;
    for (int day = 1; day <= 7; ++day) {
        weekdays << QLocale().dayName(day, QLocale::LongFormat);
    }
    const QString weekdayName =
        QInputDialog::getItem(this, tr("Add commitment"), tr("Weekday"), weekdays, 0, false, &ok);
    if (!ok) {
        return;
    }
    const int weekday = weekdays.indexOf(weekdayName) + 1;
    const QString startText = QInputDialog::getText(this, tr("Add commitment"), tr("Starts (HH:mm)"), QLineEdit::Normal,
                                                    QStringLiteral("16:00"), &ok);
    if (!ok) {
        return;
    }
    const QString endText = QInputDialog::getText(this, tr("Add commitment"), tr("Ends (HH:mm)"), QLineEdit::Normal,
                                                  QStringLiteral("18:00"), &ok);
    if (!ok) {
        return;
    }
    const QTime start = QTime::fromString(startText, QStringLiteral("HH:mm"));
    const QTime end = QTime::fromString(endText, QStringLiteral("HH:mm"));
    if (!start.isValid() || !end.isValid()) {
        m_error->setText(tr("Use HH:mm for both times."));
        m_error->setVisible(true);
        return;
    }
    const bool negotiable =
        QMessageBox::question(this, tr("Add commitment"), tr("Can this commitment move if its owner approves?")) ==
        QMessageBox::Yes;
    const QString error =
        m_facade->addParticipantCommitment(participantId, description, weekday, start, end, negotiable);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::setTutoringPreference()
{
    const QString participantId = selectedParticipantId();
    if (participantId.isEmpty()) {
        return;
    }
    bool ok = false;
    const int sessions =
        QInputDialog::getInt(this, tr("Tutoring preference"), tr("Maximum weekly sessions"), 4, 0, 100, 1, &ok);
    if (!ok) {
        return;
    }
    const QString subject = QInputDialog::getText(this, tr("Tutoring preference"), tr("Preferred subject"),
                                                  QLineEdit::Normal, QString(), &ok);
    if (!ok) {
        return;
    }
    const QString interests = QInputDialog::getText(this, tr("Tutoring preference"), tr("Interests (comma separated)"),
                                                    QLineEdit::Normal, QString(), &ok);
    if (!ok) {
        return;
    }
    const QString error = m_facade->setTutoringPreference(participantId, sessions, subject, interests);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::addStudentRequest()
{
    const QString studentId = selectedParticipantId();
    if (studentId.isEmpty()) {
        m_error->setText(tr("Select the student in the participant list first."));
        m_error->setVisible(true);
        return;
    }
    bool ok = false;
    const QString subject =
        QInputDialog::getText(this, tr("Add student request"), tr("Subject"), QLineEdit::Normal, QString(), &ok);
    if (!ok || subject.trimmed().isEmpty()) {
        return;
    }
    const int preferred =
        QInputDialog::getInt(this, tr("Add student request"), tr("Preferred minutes"), 60, 1, 600, 15, &ok);
    if (!ok) {
        return;
    }
    const int minimum =
        QInputDialog::getInt(this, tr("Add student request"), tr("Minimum minutes"), 30, 1, preferred, 15, &ok);
    if (!ok) {
        return;
    }
    const QString error = m_facade->addStudentRequest(studentId, subject, preferred, minimum);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::removeStudentRequest()
{
    const QString id = firstColumnData(m_requests);
    if (id.isEmpty()) {
        return;
    }
    const QString error = m_facade->removeStudentRequest(id);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::findTutoringMatches()
{
    const TutoringAllocationView plan = m_facade->planTutoring(m_tutoringFrom->date(), m_tutoringTo->date(),
                                                               m_tutoringGranularity->currentData().toInt());
    m_matches->clear();
    for (const TutoringMatchView& match : plan.matches) {
        auto* tutor = readOnly(match.tutorName);
        tutor->setData(match.tutorId, Qt::UserRole);
        tutor->setData(match.studentId, Qt::UserRole + 1);
        tutor->setData(match.subject, Qt::UserRole + 2);
        tutor->setData(match.start, Qt::UserRole + 3);
        tutor->setData(match.minutes, Qt::UserRole + 4);
        tutor->setData(match.score, Qt::UserRole + 5);
        tutor->setData(match.reasons, Qt::UserRole + 6);
        tutor->setData(match.alternatives.join(QLatin1Char('\n')), Qt::UserRole + 7);
        QList<QStandardItem*> row;
        row << tutor << readOnly(match.studentName) << readOnly(match.subject)
            << readOnly(QLocale().toString(match.start, QLocale::ShortFormat))
            << readOnly(tr("%1 min").arg(match.minutes)) << readOnly(QString::number(match.score, 'f', 2))
            << readOnly(match.reasons.isEmpty() ? notAvailable() : match.reasons)
            << readOnly(match.alternatives.isEmpty() ? notAvailable() : match.alternatives.join(QStringLiteral("; ")));
        applyReadOnly(row);
        m_matches->model()->appendRow(row);
    }
    QStringList lines;
    lines << plan.explanation;
    if (!plan.status.isEmpty()) {
        lines << tr("Status: %1").arg(plan.status);
    }
    if (!plan.bound.isEmpty()) {
        lines << plan.bound;
    }
    if (!plan.unassigned.isEmpty()) {
        lines << tr("Unmatched:") + QLatin1Char(' ') + plan.unassigned.join(QStringLiteral(" | "));
    }
    m_tutoringExplanation->setText(lines.join(QLatin1Char('\n')));
    m_applyTutoring->setEnabled(m_facade->canEdit() && !plan.matches.isEmpty());
}

void CoordinationPage::applyTutoringMatch()
{
    const QModelIndex current = m_matches->view()->currentIndex();
    if (!current.isValid()) {
        return;
    }
    QStandardItem* item = m_matches->model()->item(m_matches->currentSourceRow(), 0);
    if (item == nullptr) {
        return;
    }
    TutoringMatchView match;
    match.tutorId = item->data(Qt::UserRole).toString();
    match.studentId = item->data(Qt::UserRole + 1).toString();
    match.subject = item->data(Qt::UserRole + 2).toString();
    match.start = item->data(Qt::UserRole + 3).toDateTime();
    match.minutes = item->data(Qt::UserRole + 4).toInt();
    match.score = item->data(Qt::UserRole + 5).toDouble();
    match.reasons = item->data(Qt::UserRole + 6).toString();
    const QString error = m_facade->applyTutoringMatch(match);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::cancelTutoringAssignment()
{
    const QString id = firstColumnData(m_assignments);
    if (id.isEmpty()) {
        return;
    }
    const QString error = m_facade->cancelTutoringAssignment(id);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::rescheduleTutoringAssignment()
{
    const QString id = firstColumnData(m_assignments);
    if (id.isEmpty()) {
        return;
    }
    m_reassignTutoring->setProperty("sourceId", id);
    const TutoringAllocationView options =
        m_facade->tutoringRescheduleOptions(id, m_tutoringFrom->date(), m_tutoringTo->date());
    m_matches->clear();
    for (const TutoringMatchView& match : options.matches) {
        auto* tutor = readOnly(match.tutorName);
        tutor->setData(match.tutorId, Qt::UserRole);
        tutor->setData(match.studentId, Qt::UserRole + 1);
        tutor->setData(match.subject, Qt::UserRole + 2);
        tutor->setData(match.start, Qt::UserRole + 3);
        tutor->setData(match.minutes, Qt::UserRole + 4);
        tutor->setData(match.reasons, Qt::UserRole + 6);
        QList<QStandardItem*> row;
        row << tutor << readOnly(match.studentName) << readOnly(match.subject)
            << readOnly(QLocale().toString(match.start, QLocale::ShortFormat))
            << readOnly(tr("%1 min").arg(match.minutes)) << readOnly(notAvailable()) << readOnly(match.reasons)
            << readOnly(notAvailable());
        applyReadOnly(row);
        m_matches->model()->appendRow(row);
    }
    m_tutoringExplanation->setText(options.explanation);
    m_reassignTutoring->setEnabled(m_facade->canEdit() && !options.matches.isEmpty());
}

void CoordinationPage::reassignTutoring()
{
    const QModelIndex current = m_matches->view()->currentIndex();
    if (!current.isValid()) {
        return;
    }
    QStandardItem* item = m_matches->model()->item(m_matches->currentSourceRow(), 0);
    if (item == nullptr) {
        return;
    }
    const QString sourceId = m_reassignTutoring->property("sourceId").toString();
    if (sourceId.isEmpty()) {
        return;
    }
    const QString error = m_facade->reassignTutoring(sourceId, item->data(Qt::UserRole + 3).toDateTime(),
                                                     item->data(Qt::UserRole + 4).toInt());
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::formClubGroups()
{
    const ClubAllocationView plan = m_facade->planClubGroups(
        m_groupMin->value(), m_groupPreferred->value(), m_groupMax->value(), m_groupLeaderRequired->isChecked(),
        m_groupSharedAvailability->isChecked(), m_groupLeaderSkills->text(), m_groupFrom->date(), m_groupTo->date());
    m_groups->clear();
    int index = 1;
    for (const ClubGroupProposalView& group : plan.groups) {
        auto* label = readOnly(tr("Group %1").arg(index++));
        label->setData(group.memberIds, Qt::UserRole);
        label->setData(group.leaderId, Qt::UserRole + 1);
        label->setData(group.explanation, Qt::UserRole + 2);
        QList<QStandardItem*> row;
        row << label << readOnly(group.members) << readOnly(group.leader.isEmpty() ? notAvailable() : group.leader)
            << readOnly(group.preserved ? tr("Yes") : tr("No")) << readOnly(group.explanation);
        applyReadOnly(row);
        m_groups->model()->appendRow(row);
    }
    QStringList lines;
    if (!plan.warnings.isEmpty()) {
        lines << tr("Warnings:") + QLatin1Char(' ') + plan.warnings.join(QStringLiteral(" | "));
    }
    if (!plan.unassigned.isEmpty()) {
        lines << tr("Unassigned:") + QLatin1Char(' ') + plan.unassigned.join(QStringLiteral(", "));
    }
    m_groupWarnings->setText(lines.join(QLatin1Char('\n')));
    m_applyGroups->setEnabled(m_facade->canEdit() && !plan.groups.isEmpty());
}

void CoordinationPage::applyClubGroups()
{
    QList<ClubGroupProposalView> proposals;
    for (int row = 0; row < m_groups->model()->rowCount(); ++row) {
        QStandardItem* item = m_groups->model()->item(row, 0);
        if (item == nullptr) {
            continue;
        }
        ClubGroupProposalView proposal;
        proposal.memberIds = item->data(Qt::UserRole).toStringList();
        proposal.leaderId = item->data(Qt::UserRole + 1).toString();
        proposal.explanation = item->data(Qt::UserRole + 2).toString();
        proposals.push_back(std::move(proposal));
    }
    if (proposals.isEmpty()) {
        return;
    }
    if (QMessageBox::question(this, tr("Apply groups"),
                              tr("This replaces the stored coordination groups. Continue?")) != QMessageBox::Yes) {
        return;
    }
    const QString error = m_facade->applyClubGroups(proposals);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::addResource()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Add room"), tr("Name"), QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }
    const QString kind = QInputDialog::getText(this, tr("Add room"), tr("Kind (room, equipment, ...)"),
                                               QLineEdit::Normal, QStringLiteral("room"), &ok);
    if (!ok) {
        return;
    }
    const int capacity = QInputDialog::getInt(this, tr("Add room"), tr("Capacity"), 10, 1, 10000, 1, &ok);
    if (!ok) {
        return;
    }
    const QString location =
        QInputDialog::getText(this, tr("Add room"), tr("Location"), QLineEdit::Normal, QString(), &ok);
    if (!ok) {
        return;
    }
    const QString features = QInputDialog::getText(this, tr("Add room"), tr("Features (comma separated)"),
                                                   QLineEdit::Normal, QString(), &ok);
    if (!ok) {
        return;
    }
    const int setup = QInputDialog::getInt(this, tr("Add room"), tr("Setup minutes"), 0, 0, 600, 5, &ok);
    if (!ok) {
        return;
    }
    const QString error = m_facade->addResource(name, kind, capacity, location, features, setup);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::addResourceWindow()
{
    const QModelIndex current = m_resources->view()->currentIndex();
    if (!current.isValid()) {
        m_error->setText(tr("Select a room first."));
        m_error->setVisible(true);
        return;
    }
    QStandardItem* item = m_resources->model()->item(m_resources->currentSourceRow(), 0);
    if (item == nullptr) {
        return;
    }
    QDateTime from = QDateTime::currentDateTime();
    QDateTime to = from.addSecs(3600);
    if (!askDateTimeRange(this, tr("Add room availability"), &from, &to)) {
        return;
    }
    const QString error = m_facade->addResourceAvailability(item->data(Qt::UserRole).toString(), from, to);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::addRoomRequest()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Room request"));
    auto* layout = new QFormLayout(&dialog);
    auto* start = new QDateTimeEdit(QDateTime::currentDateTime(), &dialog);
    start->setCalendarPopup(true);
    auto* minutes = new QSpinBox(&dialog);
    minutes->setRange(15, 600);
    minutes->setValue(60);
    auto* attendees = new QSpinBox(&dialog);
    attendees->setRange(1, 10000);
    attendees->setValue(10);
    auto* features = new QLineEdit(&dialog);
    auto* location = new QLineEdit(&dialog);
    layout->addRow(tr("Start"), start);
    layout->addRow(tr("Minutes"), minutes);
    layout->addRow(tr("Attendees"), attendees);
    layout->addRow(tr("Required features"), features);
    layout->addRow(tr("Location"), location);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    QList<QStandardItem*> row;
    auto* startItem = readOnly(QLocale().toString(start->dateTime(), QLocale::ShortFormat));
    startItem->setData(start->dateTime(), Qt::UserRole);
    row << startItem << readOnly(QString::number(minutes->value())) << readOnly(QString::number(attendees->value()))
        << readOnly(features->text()) << readOnly(location->text());
    applyReadOnly(row);
    m_roomRequests->model()->appendRow(row);
}

void CoordinationPage::removeRoomRequest()
{
    const QModelIndex current = m_roomRequests->view()->currentIndex();
    if (!current.isValid()) {
        return;
    }
    m_roomRequests->model()->removeRow(m_roomRequests->currentSourceRow());
}

void CoordinationPage::allocateRooms()
{
    QList<RoomRequestInput> requests;
    for (int row = 0; row < m_roomRequests->model()->rowCount(); ++row) {
        QStandardItem* start = m_roomRequests->model()->item(row, 0);
        if (start == nullptr) {
            continue;
        }
        RoomRequestInput request;
        request.start = start->data(Qt::UserRole).toDateTime();
        request.minutes = m_roomRequests->model()->item(row, 1)->text().toInt();
        request.attendees = m_roomRequests->model()->item(row, 2)->text().toInt();
        for (const QString& feature :
             m_roomRequests->model()->item(row, 3)->text().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            request.features << feature.trimmed();
        }
        request.location = m_roomRequests->model()->item(row, 4)->text();
        requests.push_back(std::move(request));
    }
    const RoomAllocationView plan = m_facade->planRooms(requests);
    m_roomOptions->clear();
    for (const RoomOptionView& option : plan.options) {
        auto* room = readOnly(option.resourceName);
        room->setData(option.resourceId, Qt::UserRole);
        room->setData(option.start, Qt::UserRole + 1);
        room->setData(option.minutes, Qt::UserRole + 2);
        QList<QStandardItem*> row;
        row << room << readOnly(QLocale().toString(option.start, QLocale::ShortFormat))
            << readOnly(tr("%1 min").arg(option.minutes))
            << readOnly(option.reasons.isEmpty() ? notAvailable() : option.reasons);
        applyReadOnly(row);
        m_roomOptions->model()->appendRow(row);
    }
    QStringList lines;
    if (!plan.status.isEmpty()) {
        lines << tr("Status: %1").arg(plan.status);
    }
    lines << plan.explanation;
    if (!plan.unassigned.isEmpty()) {
        lines << tr("Unassigned:") + QLatin1Char(' ') + plan.unassigned.join(QStringLiteral(" | "));
    }
    if (!plan.conflicts.isEmpty()) {
        lines << tr("Existing conflicts:") + QLatin1Char(' ') + plan.conflicts.join(QStringLiteral(" | "));
    }
    m_roomExplanation->setText(lines.join(QLatin1Char('\n')));
    m_bookRooms->setEnabled(m_facade->canEdit() && !plan.options.isEmpty());
}

void CoordinationPage::bookRooms()
{
    QList<RoomOptionView> options;
    const QModelIndexList selected = m_roomOptions->view()->selectionModel()->selectedRows();
    const QModelIndexList rows = selected.isEmpty() ? QModelIndexList{m_roomOptions->view()->currentIndex()} : selected;
    for (const QModelIndex& index : rows) {
        if (!index.isValid()) {
            continue;
        }
        QStandardItem* item = m_roomOptions->model()->item(index.row(), 0);
        if (item == nullptr) {
            continue;
        }
        RoomOptionView option;
        option.resourceId = item->data(Qt::UserRole).toString();
        option.start = item->data(Qt::UserRole + 1).toDateTime();
        option.minutes = item->data(Qt::UserRole + 2).toInt();
        options.push_back(std::move(option));
    }
    if (options.isEmpty()) {
        return;
    }
    const QString error = m_facade->bookRooms(options);
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    refresh();
}

void CoordinationPage::findMeeting()
{
    QStringList participants;
    const QModelIndexList selected = m_participants->view()->selectionModel()->selectedRows();
    if (!selected.isEmpty()) {
        for (const QModelIndex& index : selected) {
            if (QStandardItem* item = m_participants->model()->item(index.row(), 0)) {
                participants << item->data(Qt::UserRole).toString();
            }
        }
    } else {
        for (const CoordinationSummary& summary : m_facade->coordination()) {
            participants << summary.id;
        }
    }
    if (participants.isEmpty()) {
        m_meetingExplanation->setText(tr("Add participants before searching for a meeting time."));
        return;
    }

    const MeetingPlanView plan =
        m_facade->planMeeting(participants, m_meetingDuration->currentData().toInt(), m_meetingFrom->date(),
                              m_meetingTo->date(), m_meetingQuorum->value(), m_meetingMode->currentData().toString());

    m_meetings->clear();
    for (int index = 0; index < plan.alternatives.size(); ++index) {
        const MeetingOptionView& option = plan.alternatives.at(index);
        auto* optionItem = new QStandardItem(tr("Option %1 (score %2)").arg(index + 1).arg(option.score, 0, 'f', 2));
        optionItem->setData(option.start, Qt::UserRole);
        optionItem->setData(option.durationMinutes, Qt::UserRole + 1);
        optionItem->setData(option.attendingIds.join(QLatin1Char('\x1f')), Qt::UserRole + 2);
        QList<QStandardItem*> row;
        row << optionItem << new QStandardItem(tr("%1 - %2").arg(option.startsAt, option.endsAt))
            << new QStandardItem(option.attending.isEmpty() ? notAvailable() : option.attending)
            << new QStandardItem(
                   option.needsNegotiation
                       ? tr("Needs negotiation")
                       : (option.reasons.isEmpty() ? notAvailable() : option.reasons.join(QStringLiteral("; "))));
        for (QStandardItem* item : row) {
            item->setEditable(false);
        }
        m_meetings->model()->appendRow(row);
    }

    if (plan.available) {
        m_meetingExplanation->setText(tr("%1 Status: %2").arg(plan.explanation, plan.statusText));
    } else {
        m_meetingExplanation->setText(plan.explanation.isEmpty()
                                          ? tr("No feasible time was found. That is not proof that none exists.")
                                          : plan.explanation);
    }
    m_addMeeting->setEnabled(false);
}

void CoordinationPage::addMeetingToCalendar()
{
    const QModelIndex current = m_meetings->view()->currentIndex();
    if (!current.isValid()) {
        return;
    }
    QStandardItem* item = m_meetings->model()->item(m_meetings->currentSourceRow(), 0);
    if (item == nullptr) {
        return;
    }
    const QDateTime start = item->data(Qt::UserRole).toDateTime();
    const int minutes = item->data(Qt::UserRole + 1).toInt();
    if (!start.isValid() || minutes <= 0) {
        return;
    }
    const QString title = m_meetingTitle->text().trimmed().isEmpty() ? tr("Meeting") : m_meetingTitle->text().trimmed();
    const QString error = m_facade->createEvent(title, start.date(), start.time(), minutes);
    if (!error.isEmpty()) {
        m_meetingExplanation->setText(error);
        return;
    }
    // The scheduled burden feeds the next fair search, so repeated meetings
    // rotate the inconvenient time instead of pinning it to one participant.
    const QStringList attendingIds =
        item->data(Qt::UserRole + 2).toString().split(QLatin1Char('\x1f'), Qt::SkipEmptyParts);
    const QString burdenError = m_facade->recordMeetingBurden(attendingIds, minutes);
    m_meetingExplanation->setText(burdenError.isEmpty()
        ? tr("Added \"%1\" to the calendar and recorded the attending burden.").arg(title)
        : tr("Added \"%1\" to the calendar, but the burden was not recorded: %2").arg(title, burdenError));
}

} // namespace equilorien::desktop
