#include "pages/CoordinationPage.h"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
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

    m_meetings = new DataTable({tr("Option"), tr("Time"), tr("Attendees"), tr("Conflicts")},
                                tr("No meeting options yet."), this);
    tabs->addTab(tabPage(this, {m_meetings}), tr("Meetings"));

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
}

} // namespace equilorien::desktop
