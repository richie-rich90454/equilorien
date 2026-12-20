#include "pages/CoordinationPage.h"

#include <QHBoxLayout>
#include <QComboBox>
#include <QDateEdit>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QTableView>
#include <QTabWidget>
#include <QVBoxLayout>

#include "widgets/AvailabilityGrid.h"
#ifdef EQUILORIEN_HAS_INTEROP
#include "widgets/TimetableImportDialog.h"
#include <QDialog>
#endif

namespace equilorien::desktop {
namespace {

QLabel *note(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageSubtitle"));
    label->setWordWrap(true);
    return label;
}

QWidget *tabPage(QWidget *parent, const QList<QWidget *> &widgets, int stretchIndex = 0)
{
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    for (int i = 0; i < widgets.size(); ++i) {
        layout->addWidget(widgets.at(i), i == stretchIndex ? 1 : 0);
    }
    return page;
}

} // namespace

CoordinationPage::CoordinationPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    layout->addWidget(new PageHeader(tr("Coordination"),
                                     tr("Shared availability, meetings, group allocation and tutor matching."), this));
    layout->addWidget(new Banner(
        tr("Coordination uses recorded availability and explicit allocations. Empty panels mean no data, not a guess."),
        Banner::Tone::Info, this));

    auto *toolbar = new QHBoxLayout;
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

    auto *tabs = new QTabWidget(this);

    m_participants = new DataTable({tr("Name"), tr("Role"), tr("Time zone"), tr("Availability windows")},
                                   tr("No participants yet."), this);
    tabs->addTab(tabPage(this, {m_participants}), tr("Participants"));

    m_availability = new AvailabilityGrid(this);
    tabs->addTab(tabPage(this, {note(tr("Darker cells mean more shared availability. Unknown cells stay neutral."), this),
                                m_availability}, 1), tr("Availability"));

    auto *meetingControls = new QWidget(this);
    auto *meetingControlsLayout = new QHBoxLayout(meetingControls);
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
    m_meetingExplanation = note(tr("Meeting search uses stored availability only. Unknown availability is never treated as free."), this);
    tabs->addTab(tabPage(this, {meetingControls, m_meetings, m_meetingExplanation}, 1), tr("Meetings"));

    m_allocation = new DataTable({tr("Group"), tr("Member"), tr("Responsibility"), tr("Allocated time")},
                                  tr("No group allocations yet."), this);
    tabs->addTab(tabPage(this, {m_allocation}), tr("Allocation"));

    m_tutoring = new DataTable({tr("Tutor"), tr("Student"), tr("Subject"), tr("Match basis")},
                                tr("No tutor matches yet."), this);
    tabs->addTab(tabPage(this, {m_tutoring}), tr("Tutor matching"));

    m_fairness = note(tr("Open a workspace to see fairness notes."), this);
    m_records = new QListWidget(this);
    m_records->setSelectionMode(QAbstractItemView::NoSelection);
    m_records->setFocusPolicy(Qt::NoFocus);
    tabs->addTab(tabPage(this, {m_fairness, m_records}, 1), tr("Fairness"));

    layout->addWidget(tabs, 1);

    auto showError = [this](const QString &message) {
        m_error->setText(message);
        m_error->setVisible(!message.isEmpty());
    };

    connect(m_addParticipant, &QPushButton::clicked, this, [this, showError] {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr("Add participant"), tr("Name"), QLineEdit::Normal, QString(), &ok);
        if (!ok || name.trimmed().isEmpty()) {
            return;
        }
        const QString timeZone = QInputDialog::getText(
            this, tr("Add participant"), tr("Time zone"), QLineEdit::Normal, QStringLiteral("UTC"), &ok);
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
        const QModelIndex current = m_participants->view()->currentIndex();
        if (!current.isValid()) {
            showError(tr("Select a participant first."));
            return;
        }
        const QString participantId = m_participants->model()->item(current.row(), 0)->data(Qt::UserRole).toString();
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(
            this,
            tr("Import availability"),
            tr("Paste availability, for example \"Monday: 16:00-18:00 available\"."),
            QString(),
            &ok);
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
    connect(m_participants->view()->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this] {
        m_importAvailability->setEnabled(
            m_facade->canEdit() && m_participants->view()->currentIndex().isValid());
    });
    connect(m_findMeeting, &QPushButton::clicked, this, &CoordinationPage::findMeeting);
    connect(m_addMeeting, &QPushButton::clicked, this, &CoordinationPage::addMeetingToCalendar);
    connect(m_meetings->view()->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this] { m_addMeeting->setEnabled(m_facade->canEdit()
                                                   && m_meetings->view()->currentIndex().isValid()); });
#ifdef EQUILORIEN_HAS_INTEROP
    connect(m_importTimetable, &QPushButton::clicked, this, [this, showError] {
        const QModelIndex current = m_participants->view()->currentIndex();
        if (!current.isValid()) {
            showError(tr("Select a participant first."));
            return;
        }
        const QString participantId =
            m_participants->model()->item(current.row(), 0)->data(Qt::UserRole).toString();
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

    refresh();
}

void CoordinationPage::refresh()
{
    m_records->clear();
    for (const CoordinationSummary &item : m_facade->coordination()) {
        m_records->addItem(item.detail.isEmpty()
            ? item.title
            : tr("%1 - %2").arg(item.title, item.detail));
    }

    m_participants->clear();
    for (const CoordinationSummary &participant : m_facade->coordination()) {
        auto *name = new QStandardItem(participant.title);
        name->setData(participant.id, Qt::UserRole);
        QList<QStandardItem *> row;
        row << name
            << new QStandardItem(notAvailable())
            << new QStandardItem(participant.timeZone.isEmpty() ? notAvailable() : participant.timeZone)
            << new QStandardItem(QString::number(participant.availabilityWindows));
        for (QStandardItem *item : row) {
            item->setEditable(false);
        }
        m_participants->model()->appendRow(row);
    }

    m_addParticipant->setEnabled(m_facade->canEdit());
    m_importAvailability->setEnabled(
        m_facade->canEdit() && m_participants->view()->currentIndex().isValid());
#ifdef EQUILORIEN_HAS_INTEROP
    m_importTimetable->setEnabled(
        m_facade->canEdit() && m_participants->view()->currentIndex().isValid());
#endif

    if (!m_facade->status().isOpen) {
        m_fairness->setText(tr("Open a workspace to see fairness notes."));
        m_error->setVisible(false);
    } else if (m_records->count() == 0) {
        m_fairness->setText(tr("No fairness notes yet. They appear once participants and allocations exist."));
    } else {
        m_fairness->setText(tr("Coordination notes from the workspace are listed below. Allocation fairness is a model-based estimate."));
    }

    m_availability->setAvailability(m_facade->availabilityHeatmap(QDate::currentDate()));
    m_findMeeting->setEnabled(m_facade->status().isOpen);
    m_addMeeting->setEnabled(m_facade->canEdit() && m_meetings->view()->currentIndex().isValid());
}

void CoordinationPage::findMeeting()
{
    QStringList participants;
    const QModelIndexList selected = m_participants->view()->selectionModel()->selectedRows();
    if (!selected.isEmpty()) {
        for (const QModelIndex &index : selected) {
            if (QStandardItem *item = m_participants->model()->item(index.row(), 0)) {
                participants << item->data(Qt::UserRole).toString();
            }
        }
    } else {
        for (const CoordinationSummary &summary : m_facade->coordination()) {
            participants << summary.id;
        }
    }
    if (participants.isEmpty()) {
        m_meetingExplanation->setText(tr("Add participants before searching for a meeting time."));
        return;
    }

    const MeetingPlanView plan = m_facade->planMeeting(
        participants,
        m_meetingDuration->currentData().toInt(),
        m_meetingFrom->date(),
        m_meetingTo->date(),
        m_meetingQuorum->value(),
        m_meetingMode->currentData().toString());

    m_meetings->clear();
    for (int index = 0; index < plan.alternatives.size(); ++index) {
        const MeetingOptionView &option = plan.alternatives.at(index);
        auto *optionItem = new QStandardItem(
            tr("Option %1 (score %2)").arg(index + 1).arg(option.score, 0, 'f', 2));
        optionItem->setData(option.start, Qt::UserRole);
        optionItem->setData(option.durationMinutes, Qt::UserRole + 1);
        QList<QStandardItem *> row;
        row << optionItem
            << new QStandardItem(tr("%1 - %2").arg(option.startsAt, option.endsAt))
            << new QStandardItem(option.attending.isEmpty() ? notAvailable() : option.attending)
            << new QStandardItem(option.needsNegotiation
                    ? tr("Needs negotiation")
                    : (option.reasons.isEmpty() ? notAvailable() : option.reasons.join(QStringLiteral("; "))));
        for (QStandardItem *item : row) {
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
    QStandardItem *item = m_meetings->model()->item(current.row(), 0);
    if (item == nullptr) {
        return;
    }
    const QDateTime start = item->data(Qt::UserRole).toDateTime();
    const int minutes = item->data(Qt::UserRole + 1).toInt();
    if (!start.isValid() || minutes <= 0) {
        return;
    }
    const QString title = m_meetingTitle->text().trimmed().isEmpty()
        ? tr("Meeting")
        : m_meetingTitle->text().trimmed();
    const QString error = m_facade->createEvent(title, start.date(), start.time(), minutes);
    m_meetingExplanation->setText(error.isEmpty()
        ? tr("Added \"%1\" to the calendar.").arg(title)
        : error);
}

} // namespace equilorien::desktop
