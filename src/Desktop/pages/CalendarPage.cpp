#include "pages/CalendarPage.h"

#include <QCalendarWidget>
#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateEdit>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMap>
#include <QPair>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "widgets/AvailabilityGrid.h"
#include "widgets/WeekGridWidget.h"

namespace equilorien::desktop {
namespace {

constexpr int IdRole = Qt::UserRole;
constexpr int LockedRole = Qt::UserRole + 1;

QString timeRange(const ScheduleEntry &entry)
{
    if (!entry.start.isValid()) {
        return QCoreApplication::translate("CalendarPage", "All day");
    }
    if (entry.durationMinutes <= 0) {
        return formatTime(entry.start);
    }
    const QTime end = entry.start.addSecs(entry.durationMinutes * 60);
    return QStringLiteral("%1 - %2").arg(formatTime(entry.start), formatTime(end));
}

bool askDate(QWidget *parent, const QString &title, QDate *date)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    auto *edit = new QDateEdit(*date, &dialog);
    edit->setCalendarPopup(true);
    layout->addWidget(edit);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    *date = edit->date();
    return true;
}

void appendRow(DataTable *table, const QStringList &values, const QString &id = QString(), bool locked = false)
{
    QList<QStandardItem *> row;
    for (const QString &value : values) {
        auto *item = new QStandardItem(value);
        item->setEditable(false);
        row << item;
    }
    if (!id.isEmpty() && !row.isEmpty()) {
        row.first()->setData(id, IdRole);
        row.first()->setData(locked, LockedRole);
    }
    table->model()->appendRow(row);
}

} // namespace

CalendarPage::CalendarPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
    , m_anchorDate(QDate::currentDate())
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    auto *header = new PageHeader(tr("Calendar"), QString(), this);
    auto *previous = new QPushButton(QStringLiteral("\u2039"), header);
    previous->setAccessibleName(tr("Previous period"));
    auto *today = new QPushButton(tr("Today"), header);
    auto *next = new QPushButton(QStringLiteral("\u203A"), header);
    next->setAccessibleName(tr("Next period"));
    m_viewCombo = new QComboBox(header);
    m_viewCombo->setAccessibleName(tr("Calendar view"));
    m_viewCombo->addItems({tr("Day"), tr("Two days"), tr("Three days"), tr("Workweek"), tr("Week"),
                           tr("Month"), tr("Year"), tr("Timeline"), tr("Agenda"), tr("Workload"),
                           tr("Academic calendar"), tr("Multi-person availability")});
    header->addAction(previous);
    header->addAction(today);
    header->addAction(next);
    header->addAction(m_viewCombo);
    layout->addWidget(header);

    auto *filterRow = new QHBoxLayout;
    filterRow->setSpacing(8);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search scheduled entries"));
    m_search->setClearButtonEnabled(true);
    m_search->setAccessibleName(tr("Search scheduled entries"));
    m_kindFilter = new QComboBox(this);
    m_kindFilter->setAccessibleName(tr("Filter scheduled entries by kind"));
    m_kindFilter->addItem(tr("All entries"), QString());
    m_kindFilter->addItem(tr("Calendar events"), QStringLiteral("event"));
    m_kindFilter->addItem(tr("Planned sessions"), QStringLiteral("planned session"));
    m_kindFilter->addItem(tr("Recorded sessions"), QStringLiteral("actual session"));
    filterRow->addWidget(m_search, 1);
    filterRow->addWidget(m_kindFilter);
    layout->addLayout(filterRow);

    m_rangeHint = new QLabel(this);
    m_rangeHint->setObjectName(QStringLiteral("pageSubtitle"));
    m_rangeHint->setWordWrap(true);
    layout->addWidget(m_rangeHint);

    m_views = new QStackedWidget(this);

    m_grid = new WeekGridWidget(m_views);
    m_views->addWidget(m_grid);

    auto *monthPage = new QWidget(m_views);
    auto *monthLayout = new QVBoxLayout(monthPage);
    monthLayout->setContentsMargins(0, 0, 0, 0);
    m_month = new QCalendarWidget(monthPage);
    m_month->setGridVisible(false);
    m_month->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    m_month->setFirstDayOfWeek(Qt::Monday);
    m_monthSummary = new QLabel(monthPage);
    m_monthSummary->setWordWrap(true);
    monthLayout->addWidget(m_month, 1);
    monthLayout->addWidget(m_monthSummary);
    m_views->addWidget(monthPage);

    auto *yearPage = new QWidget(m_views);
    auto *yearLayout = new QVBoxLayout(yearPage);
    yearLayout->setContentsMargins(0, 0, 0, 0);
    m_year = new DataTable({tr("Month"), tr("Entries"), tr("Scheduled time")},
                           tr("No scheduled entries in this year."), yearPage);
    yearLayout->addWidget(m_year);
    m_views->addWidget(yearPage);

    auto *timelinePage = new QWidget(m_views);
    auto *timelineLayout = new QVBoxLayout(timelinePage);
    timelineLayout->setContentsMargins(0, 0, 0, 0);
    m_timeline = new DataTable({tr("Date"), tr("Time"), tr("Title"), tr("Kind"), tr("Duration"), tr("Conflict")},
                               tr("No scheduled entries in this period."), timelinePage);
    timelineLayout->addWidget(m_timeline);
    m_views->addWidget(timelinePage);

    auto *agendaPage = new QWidget(m_views);
    auto *agendaLayout = new QVBoxLayout(agendaPage);
    agendaLayout->setContentsMargins(0, 0, 0, 0);
    m_agenda = new DataTable({tr("Date"), tr("Time"), tr("Title"), tr("Kind"), tr("Duration"), tr("Conflict")},
                             tr("No scheduled entries in this period."), agendaPage);
    m_lockButton = new QPushButton(tr("Lock entry"), agendaPage);
    m_lockButton->setEnabled(false);
    m_occurrenceButton = new QPushButton(tr("Occurrences..."), agendaPage);
    m_occurrenceButton->setEnabled(false);
    auto *agendaActions = new QHBoxLayout;
    agendaActions->addWidget(m_lockButton);
    agendaActions->addWidget(m_occurrenceButton);
    agendaActions->addStretch(1);
    agendaLayout->addWidget(m_agenda);
    agendaLayout->addLayout(agendaActions);
    m_views->addWidget(agendaPage);

    auto *workloadPage = new QWidget(m_views);
    auto *workloadLayout = new QVBoxLayout(workloadPage);
    workloadLayout->setContentsMargins(0, 0, 0, 0);
    m_workload = new DataTable({tr("Day"), tr("Entries"), tr("Planned"), tr("Recorded")},
                               tr("No workload in this period."), workloadPage);
    workloadLayout->addWidget(m_workload);
    m_views->addWidget(workloadPage);

    auto *academicPage = new QWidget(m_views);
    auto *academicLayout = new QVBoxLayout(academicPage);
    academicLayout->setContentsMargins(0, 0, 0, 0);
    m_academic = new DataTable({tr("Course"), tr("Assessment"), tr("Due"), tr("Status"), tr("Recorded score")},
                               tr("No assessments are stored in this workspace."), academicPage);
    academicLayout->addWidget(m_academic);
    m_views->addWidget(academicPage);

    auto *availabilityPage = new QWidget(m_views);
    auto *availabilityLayout = new QVBoxLayout(availabilityPage);
    availabilityLayout->setContentsMargins(0, 0, 0, 0);
    m_availability = new AvailabilityGrid(availabilityPage);
    availabilityLayout->addWidget(m_availability);
    m_views->addWidget(availabilityPage);

    layout->addWidget(m_views, 1);

    m_feedback = new QLabel(this);
    m_feedback->setObjectName(QStringLiteral("pageSubtitle"));
    m_feedback->setWordWrap(true);
    layout->addWidget(m_feedback);

    connect(previous, &QPushButton::clicked, this, [this] { shiftRange(-1); });
    connect(next, &QPushButton::clicked, this, [this] { shiftRange(1); });
    connect(today, &QPushButton::clicked, this, &CalendarPage::goToToday);
    connect(m_viewCombo, &QComboBox::currentIndexChanged, this, [this](int) { applyView(); });
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &) { applyFilters(); });
    connect(m_kindFilter, &QComboBox::currentIndexChanged, this, [this](int) { applyFilters(); });
    connect(m_grid, &WeekGridWidget::focusedDateChanged, this, [this](const QDate &date) {
        if (currentView() <= ViewKind::Week) {
            m_anchorDate = date;
            updateRangeLabel();
        }
    });
    connect(m_grid, &WeekGridWidget::entryMoved, this, &CalendarPage::relocateEntry);
    connect(m_grid, &WeekGridWidget::entryResized, this, &CalendarPage::resizeEntry);
    connect(m_month, &QCalendarWidget::clicked, this, [this](const QDate &date) {
        m_anchorDate = date;
        refresh();
    });
    connect(m_agenda->view(), &QTableView::doubleClicked, this, [this](const QModelIndex &index) {
        if (index.isValid()) {
            m_agenda->view()->selectRow(index.row());
            lockSelected();
        }
    });
    connect(m_agenda->view()->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &CalendarPage::updateLockAction);
    connect(m_timeline->view()->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &CalendarPage::updateLockAction);
    connect(m_lockButton, &QPushButton::clicked, this, &CalendarPage::lockSelected);
    connect(m_occurrenceButton, &QPushButton::clicked, this, &CalendarPage::editOccurrences);

    auto *copyAction = new QAction(this);
    copyAction->setShortcut(QKeySequence::Copy);
    addAction(copyAction);
    connect(copyAction, &QAction::triggered, this, &CalendarPage::copySelected);
    auto *pasteAction = new QAction(this);
    pasteAction->setShortcut(QKeySequence::Paste);
    addAction(pasteAction);
    connect(pasteAction, &QAction::triggered, this, &CalendarPage::pasteClipboard);

    m_clock = new QTimer(this);
    m_clock->setInterval(60 * 1000);
    connect(m_clock, &QTimer::timeout, this, [this] {
        m_grid->setNow(QDateTime::currentDateTime());
    });
    m_clock->start();

    applyView();
}

CalendarPage::ViewKind CalendarPage::currentView() const
{
    return static_cast<ViewKind>(std::max(0, m_viewCombo->currentIndex()));
}

int CalendarPage::gridDayCount() const
{
    switch (currentView()) {
    case ViewKind::Day:
        return 1;
    case ViewKind::TwoDays:
        return 2;
    case ViewKind::ThreeDays:
        return 3;
    case ViewKind::Workweek:
        return 5;
    default:
        return 7;
    }
}

void CalendarPage::refresh()
{
    const auto range = visibleRange();
    m_entries = m_facade->schedule(range.first, range.second);
    m_grid->setNow(QDateTime::currentDateTime());

    {
        const QSignalBlocker blocker(m_month);
        m_month->setSelectedDate(m_anchorDate);
    }

    applyFilters();
}

void CalendarPage::applyFilters()
{
    const QString needle = m_search->text().trimmed();
    const QString kind = m_kindFilter->currentData().toString();
    m_visible.clear();
    for (const ScheduleEntry &entry : m_entries) {
        if (!needle.isEmpty()
            && !entry.title.contains(needle, Qt::CaseInsensitive)
            && !entry.kind.contains(needle, Qt::CaseInsensitive)) {
            continue;
        }
        if (!kind.isEmpty() && entry.kind != kind) {
            continue;
        }
        m_visible.push_back(entry);
    }

    m_grid->setEntries(m_visible);
    updateRangeLabel();
    updateMonthSummary();
    populateAgenda();
    populateTimeline();
    populateYear();
    populateWorkload();
    populateAcademic();
    populateAvailability();
    updateLockAction();
}

void CalendarPage::applyView()
{
    switch (currentView()) {
    case ViewKind::Day:
    case ViewKind::TwoDays:
    case ViewKind::ThreeDays:
    case ViewKind::Workweek:
    case ViewKind::Week: {
        const QDate start = (currentView() == ViewKind::Week || currentView() == ViewKind::Workweek)
            ? weekStart()
            : m_anchorDate;
        m_grid->setDays(start, gridDayCount());
        m_views->setCurrentIndex(0);
        break;
    }
    case ViewKind::Month:
        m_views->setCurrentIndex(1);
        break;
    case ViewKind::Year:
        m_views->setCurrentIndex(2);
        break;
    case ViewKind::Timeline:
        m_views->setCurrentIndex(3);
        break;
    case ViewKind::Agenda:
        m_views->setCurrentIndex(4);
        break;
    case ViewKind::Workload:
        m_views->setCurrentIndex(5);
        break;
    case ViewKind::Academic:
        m_views->setCurrentIndex(6);
        break;
    case ViewKind::MultiPerson:
        m_views->setCurrentIndex(7);
        break;
    }
    refresh();
}

void CalendarPage::shiftRange(int direction)
{
    switch (currentView()) {
    case ViewKind::Day:
        m_anchorDate = m_anchorDate.addDays(direction);
        break;
    case ViewKind::TwoDays:
        m_anchorDate = m_anchorDate.addDays(2 * direction);
        break;
    case ViewKind::ThreeDays:
        m_anchorDate = m_anchorDate.addDays(3 * direction);
        break;
    case ViewKind::Workweek:
    case ViewKind::Week:
        m_anchorDate = m_anchorDate.addDays(7 * direction);
        break;
    case ViewKind::Month:
        m_anchorDate = m_anchorDate.addMonths(direction);
        break;
    case ViewKind::Year:
        m_anchorDate = m_anchorDate.addYears(direction);
        break;
    default:
        m_anchorDate = m_anchorDate.addDays(7 * direction);
        break;
    }
    applyView();
}

void CalendarPage::goToToday()
{
    m_anchorDate = QDate::currentDate();
    m_grid->goToToday();
    applyView();
}

QDate CalendarPage::weekStart() const
{
    return m_anchorDate.addDays(-(m_anchorDate.dayOfWeek() - 1));
}

QPair<QDate, QDate> CalendarPage::visibleRange() const
{
    switch (currentView()) {
    case ViewKind::Day:
        return {m_anchorDate, m_anchorDate};
    case ViewKind::TwoDays:
        return {m_anchorDate, m_anchorDate.addDays(1)};
    case ViewKind::ThreeDays:
        return {m_anchorDate, m_anchorDate.addDays(2)};
    case ViewKind::Workweek:
        return {weekStart(), weekStart().addDays(4)};
    case ViewKind::Month: {
        const QDate first(m_anchorDate.year(), m_anchorDate.month(), 1);
        return {first, first.addMonths(1).addDays(-1)};
    }
    case ViewKind::Year: {
        const QDate first(m_anchorDate.year(), 1, 1);
        return {first, QDate(m_anchorDate.year(), 12, 31)};
    }
    case ViewKind::Academic:
        return {m_anchorDate, m_anchorDate.addDays(90)};
    default:
        return {weekStart(), weekStart().addDays(6)};
    }
}

void CalendarPage::updateRangeLabel()
{
    const auto range = visibleRange();
    const QString period = range.first == range.second
        ? QLocale().toString(range.first, QLocale::LongFormat)
        : QStringLiteral("%1 - %2")
              .arg(QLocale().toString(range.first, QStringLiteral("d MMM yyyy")),
                   QLocale().toString(range.second, QStringLiteral("d MMM yyyy")));

    const int count = m_visible.size();
    const QString countText = count == 0
        ? tr("No scheduled entries")
        : (count == 1 ? tr("1 scheduled entry") : tr("%1 scheduled entries").arg(count));
    const int conflicts = conflictIds().size();
    const QString conflictText = conflicts == 0
        ? tr("No overlaps")
        : (conflicts == 1 ? tr("1 entry overlaps another") : tr("%1 entries overlap others").arg(conflicts));
    m_rangeHint->setText(QStringLiteral("%1  \u00B7  %2  \u00B7  %3").arg(period, countText, conflictText));
}

QSet<QString> CalendarPage::conflictIds() const
{
    QSet<QString> result;
    QMap<QDate, QList<const ScheduleEntry *>> byDate;
    for (const ScheduleEntry &entry : m_visible) {
        if (entry.date.isValid() && entry.start.isValid() && entry.durationMinutes > 0) {
            byDate[entry.date].push_back(&entry);
        }
    }
    for (auto it = byDate.constBegin(); it != byDate.constEnd(); ++it) {
        const QList<const ScheduleEntry *> &day = it.value();
        for (int i = 0; i < day.size(); ++i) {
            const int startI = day[i]->start.hour() * 60 + day[i]->start.minute();
            const int endI = startI + day[i]->durationMinutes;
            for (int j = i + 1; j < day.size(); ++j) {
                const int startJ = day[j]->start.hour() * 60 + day[j]->start.minute();
                const int endJ = startJ + day[j]->durationMinutes;
                if (startI < endJ && startJ < endI) {
                    result.insert(day[i]->id);
                    result.insert(day[j]->id);
                }
            }
        }
    }
    return result;
}

void CalendarPage::updateMonthSummary()
{
    if (currentView() != ViewKind::Month) {
        return;
    }
    const int count = m_visible.size();
    if (!m_facade->status().isOpen) {
        m_monthSummary->setText(tr("Open a workspace to see scheduled entries."));
    } else if (count == 0) {
        m_monthSummary->setText(tr("No scheduled entries in this month."));
    } else if (count == 1) {
        m_monthSummary->setText(tr("1 scheduled entry in this month."));
    } else {
        m_monthSummary->setText(tr("%1 scheduled entries in this month.").arg(count));
    }
}

void CalendarPage::populateAgenda()
{
    const QSet<QString> conflicts = conflictIds();
    m_agenda->clear();
    QList<ScheduleEntry> sorted = m_visible;
    std::sort(sorted.begin(), sorted.end(), [](const ScheduleEntry &a, const ScheduleEntry &b) {
        if (a.date != b.date) {
            return a.date < b.date;
        }
        return a.start < b.start;
    });
    for (const ScheduleEntry &entry : sorted) {
        appendRow(m_agenda,
                  {entry.date.isValid() ? QLocale().toString(entry.date, QLocale::ShortFormat) : notAvailable(),
                   entry.start.isValid() ? formatTime(entry.start) : tr("All day"),
                   entry.title,
                   entry.kind.isEmpty() ? tr("Unspecified") : entry.kind,
                   entry.durationMinutes > 0 ? formatDuration(entry.durationMinutes) : notAvailable(),
                   conflicts.contains(entry.id) ? tr("Overlap") : tr("None")},
                  entry.id,
                  entry.locked);
    }
}

void CalendarPage::populateTimeline()
{
    const QSet<QString> conflicts = conflictIds();
    m_timeline->clear();
    QList<ScheduleEntry> sorted = m_visible;
    std::sort(sorted.begin(), sorted.end(), [](const ScheduleEntry &a, const ScheduleEntry &b) {
        if (a.date != b.date) {
            return a.date < b.date;
        }
        if (a.start != b.start) {
            return a.start < b.start;
        }
        return a.title < b.title;
    });
    for (const ScheduleEntry &entry : sorted) {
        appendRow(m_timeline,
                  {entry.date.isValid() ? QLocale().toString(entry.date, QLocale::ShortFormat) : notAvailable(),
                   timeRange(entry),
                   entry.title,
                   entry.kind.isEmpty() ? tr("Unspecified") : entry.kind,
                   entry.durationMinutes > 0 ? formatDuration(entry.durationMinutes) : notAvailable(),
                   conflicts.contains(entry.id) ? tr("Overlap") : tr("None")},
                  entry.id,
                  entry.locked);
    }
}

void CalendarPage::populateYear()
{
    m_year->clear();
    if (currentView() != ViewKind::Year) {
        return;
    }
    for (int month = 1; month <= 12; ++month) {
        int count = 0;
        int minutes = 0;
        for (const ScheduleEntry &entry : m_visible) {
            if (entry.date.isValid() && entry.date.year() == m_anchorDate.year()
                && entry.date.month() == month) {
                ++count;
                minutes += std::max(0, entry.durationMinutes);
            }
        }
        appendRow(m_year,
                  {QLocale().monthName(month), QString::number(count),
                   minutes > 0 ? formatDuration(minutes) : notAvailable()});
    }
}

void CalendarPage::populateWorkload()
{
    m_workload->clear();
    if (currentView() != ViewKind::Workload && currentView() != ViewKind::Week) {
        return;
    }
    const auto range = visibleRange();
    for (QDate day = range.first; day <= range.second; day = day.addDays(1)) {
        int count = 0;
        int planned = 0;
        int recorded = 0;
        for (const ScheduleEntry &entry : m_visible) {
            if (entry.date != day) {
                continue;
            }
            ++count;
            if (entry.kind == QLatin1String("actual session")) {
                recorded += std::max(0, entry.durationMinutes);
            } else {
                planned += std::max(0, entry.durationMinutes);
            }
        }
        appendRow(m_workload,
                  {QLocale().toString(day, QLocale::ShortFormat), QString::number(count),
                   planned > 0 ? formatDuration(planned) : notAvailable(),
                   recorded > 0 ? formatDuration(recorded) : notAvailable()});
    }
}

void CalendarPage::populateAcademic()
{
    m_academic->clear();
    if (currentView() != ViewKind::Academic) {
        return;
    }
    for (const AssessmentSummary &assessment : m_facade->assessments()) {
        appendRow(m_academic,
                  {assessment.courseCode.isEmpty() ? notAvailable() : assessment.courseCode,
                   assessment.title,
                   assessment.dueDate.isValid() ? formatDate(assessment.dueDate) : notAvailable(),
                   assessment.status.isEmpty() ? notAvailable() : assessment.status,
                   assessment.hasRecordedScore ? QString::number(assessment.recordedScore) : notAvailable()});
    }
}

void CalendarPage::populateAvailability()
{
    if (currentView() != ViewKind::MultiPerson) {
        return;
    }
    m_availability->setAvailability(m_facade->availabilityHeatmap(weekStart()));
}

void CalendarPage::updateLockAction()
{
    QTableView *view = nullptr;
    if (currentView() == ViewKind::Agenda) {
        view = m_agenda->view();
    } else if (currentView() == ViewKind::Timeline) {
        view = m_timeline->view();
    }
    QModelIndex index;
    if (view != nullptr && view->selectionModel() != nullptr) {
        const auto rows = view->selectionModel()->selectedRows();
        if (!rows.isEmpty()) {
            index = rows.first();
        }
    }
    if (!index.isValid()) {
        m_lockButton->setEnabled(false);
        m_lockButton->setText(tr("Lock entry"));
        m_lockButton->setToolTip(tr("Select an entry in the agenda or timeline."));
        m_occurrenceButton->setEnabled(false);
        m_occurrenceButton->setToolTip(tr("Select an entry in the agenda or timeline."));
        return;
    }
    const bool locked = index.sibling(index.row(), 0).data(LockedRole).toBool();
    m_lockButton->setText(locked ? tr("Unlock entry") : tr("Lock entry"));
    m_lockButton->setEnabled(m_facade->canEdit());
    m_lockButton->setToolTip(m_facade->canEdit()
        ? tr("Locked entries cannot be moved, resized or edited.")
        : tr("Requires an open, writable workspace."));
    m_occurrenceButton->setEnabled(m_facade->canEdit());
    m_occurrenceButton->setToolTip(m_facade->canEdit()
        ? tr("Exclude or move single occurrences of this entry.")
        : tr("Requires an open, writable workspace."));
}

void CalendarPage::lockSelected()
{
    QTableView *view = currentView() == ViewKind::Timeline ? m_timeline->view() : m_agenda->view();
    if (view->selectionModel() == nullptr) {
        return;
    }
    const auto rows = view->selectionModel()->selectedRows();
    if (rows.isEmpty()) {
        return;
    }
    const QModelIndex index = rows.first();
    const QString id = index.sibling(index.row(), 0).data(IdRole).toString();
    const bool locked = index.sibling(index.row(), 0).data(LockedRole).toBool();
    const QString error = m_facade->lockEntry(id, !locked);
    m_feedback->setText(error.isEmpty() ? (locked ? tr("Entry unlocked.") : tr("Entry locked.")) : error);
    refresh();
}

void CalendarPage::editOccurrences()
{
    QTableView *view = currentView() == ViewKind::Timeline ? m_timeline->view() : m_agenda->view();
    if (view == nullptr || view->selectionModel() == nullptr) {
        m_feedback->setText(tr("Open the agenda or timeline view to edit occurrences."));
        return;
    }
    const auto rows = view->selectionModel()->selectedRows();
    if (rows.isEmpty()) {
        return;
    }
    const QString id = rows.first().sibling(rows.first().row(), 0).data(IdRole).toString();
    ScheduleEntry entry;
    for (const ScheduleEntry &candidate : m_visible) {
        if (candidate.id == id) {
            entry = candidate;
        }
    }
    if (entry.id.isEmpty()) {
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Recurrence of %1").arg(entry.title));
    auto *layout = new QVBoxLayout(&dialog);
    auto *hint = new QLabel(&dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *list = new QListWidget(&dialog);
    layout->addWidget(list);

    auto reload = [this, &entry, list] {
        list->clear();
        if (!m_facade->hasRecurrenceSeries(entry.id)) {
            return;
        }
        for (const RecurrenceOccurrenceView &occurrence :
             m_facade->recurrenceOccurrences(entry.id, entry.date.addDays(-30), entry.date.addDays(90))) {
            QString text = occurrence.nominalDate;
            if (occurrence.excluded) {
                text += tr(" (excluded)");
            } else if (occurrence.moved) {
                text += tr(" -> %1 (moved)").arg(occurrence.actualDate);
            }
            auto *item = new QListWidgetItem(text, list);
            item->setData(Qt::UserRole, occurrence.nominalDate);
        }
    };
    auto selectedDate = [list]() -> QDate {
        QListWidgetItem *item = list->currentItem();
        return item == nullptr ? QDate()
                               : QDate::fromString(item->data(Qt::UserRole).toString(), Qt::ISODate);
    };

    if (!m_facade->hasRecurrenceSeries(entry.id)) {
        hint->setText(tr("This entry has no recurrence series yet."));
        auto *form = new QFormLayout;
        auto *frequency = new QComboBox(&dialog);
        frequency->addItems({tr("Daily"), tr("Weekly"), tr("Monthly"), tr("Yearly")});
        frequency->setCurrentIndex(1);
        auto *interval = new QSpinBox(&dialog);
        interval->setRange(1, 52);
        form->addRow(tr("Repeats"), frequency);
        form->addRow(tr("Every"), interval);
        layout->addLayout(form);
        auto *create = new QPushButton(tr("Create series"), &dialog);
        layout->addWidget(create);
        connect(create, &QPushButton::clicked, &dialog, [this, &entry, frequency, interval, hint, &reload] {
            static const char *const names[] = {"daily", "weekly", "monthly", "yearly"};
            const QString error = m_facade->createRecurrenceSeries(
                entry.id,
                entry.date,
                entry.start.isValid() ? entry.start : QTime(0, 0),
                std::max(5, entry.durationMinutes),
                QString::fromLatin1(names[frequency->currentIndex()]),
                interval->value());
            hint->setText(error.isEmpty() ? tr("Series created. Reopen this dialog to edit occurrences.") : error);
            reload();
        });
    } else {
        hint->setText(tr("Select an occurrence, then exclude it, move it or restore it."));
        auto *actions = new QHBoxLayout;
        auto *exclude = new QPushButton(tr("Exclude"), &dialog);
        auto *move = new QPushButton(tr("Move..."), &dialog);
        auto *restore = new QPushButton(tr("Restore"), &dialog);
        actions->addWidget(exclude);
        actions->addWidget(move);
        actions->addWidget(restore);
        layout->addLayout(actions);

        connect(exclude, &QPushButton::clicked, &dialog, [this, &entry, &selectedDate, hint, &reload] {
            const QDate date = selectedDate();
            if (!date.isValid()) {
                hint->setText(tr("Select an occurrence first."));
                return;
            }
            hint->setText(m_facade->excludeOccurrence(entry.id, date));
            reload();
        });
        connect(move, &QPushButton::clicked, &dialog, [this, &entry, &selectedDate, hint, &reload, &dialog] {
            const QDate date = selectedDate();
            if (!date.isValid()) {
                hint->setText(tr("Select an occurrence first."));
                return;
            }
            QDate movedTo = date.addDays(1);
            if (!askDate(&dialog, tr("Move occurrence"), &movedTo)) {
                return;
            }
            hint->setText(m_facade->moveOccurrence(entry.id, date, movedTo));
            reload();
        });
        connect(restore, &QPushButton::clicked, &dialog, [this, &entry, &selectedDate, hint, &reload] {
            const QDate date = selectedDate();
            if (!date.isValid()) {
                hint->setText(tr("Select an occurrence first."));
                return;
            }
            hint->setText(m_facade->restoreOccurrence(entry.id, date));
            reload();
        });
        reload();
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
    refresh();
}

void CalendarPage::copySelected()
{
    QTableView *view = currentView() == ViewKind::Timeline ? m_timeline->view()
        : (currentView() == ViewKind::Agenda ? m_agenda->view() : nullptr);
    if (view == nullptr || view->selectionModel() == nullptr) {
        m_feedback->setText(tr("Open the agenda or timeline view to copy entries."));
        return;
    }
    m_clipboard.clear();
    for (const QModelIndex &index : view->selectionModel()->selectedRows()) {
        const QString id = index.sibling(index.row(), 0).data(IdRole).toString();
        for (const ScheduleEntry &entry : m_visible) {
            if (entry.id == id) {
                m_clipboard.push_back(ClipboardEntry{entry.title, std::max(5, entry.durationMinutes)});
                break;
            }
        }
    }
    m_feedback->setText(m_clipboard.isEmpty()
        ? tr("Select one or more entries to copy.")
        : (m_clipboard.size() == 1 ? tr("Copied 1 entry.") : tr("Copied %1 entries.").arg(m_clipboard.size())));
}

void CalendarPage::pasteClipboard()
{
    if (m_clipboard.isEmpty()) {
        m_feedback->setText(tr("Nothing has been copied yet."));
        return;
    }
    if (!m_facade->canEdit()) {
        m_feedback->setText(tr("Pasting requires an open, writable workspace."));
        return;
    }
    const QDate date = m_grid->focusedDate();
    int minutes = m_grid->focusedMinutes();
    for (const ClipboardEntry &entry : m_clipboard) {
        const QTime start(minutes / 60, minutes % 60);
        const QString error = m_facade->createEvent(entry.title, date, start, entry.minutes);
        if (!error.isEmpty()) {
            m_feedback->setText(error);
            refresh();
            return;
        }
        minutes += entry.minutes;
    }
    m_feedback->setText(m_clipboard.size() == 1
        ? tr("Pasted 1 entry.")
        : tr("Pasted %1 entries.").arg(m_clipboard.size()));
    refresh();
}

void CalendarPage::relocateEntry(const QString &id, const QDate &date, const QTime &time)
{
    const QString error = m_facade->moveEntry(id, date, time);
    m_feedback->setText(error);
    refresh();
}

void CalendarPage::resizeEntry(const QString &id, int minutes)
{
    const QString error = m_facade->editEntryDuration(id, minutes);
    m_feedback->setText(error);
    refresh();
}

} // namespace equilorien::desktop
