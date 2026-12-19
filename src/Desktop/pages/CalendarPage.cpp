#include "pages/CalendarPage.h"

#include <QCalendarWidget>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPair>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "widgets/WeekGridWidget.h"

namespace equilorien::desktop {

CalendarPage::CalendarPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
    , m_anchorDate(QDate::currentDate())
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    auto *header = new PageHeader(tr("Calendar"), QString(), this);
    m_rangeHint = new QLabel(this);
    m_rangeHint->setObjectName(QStringLiteral("pageSubtitle"));
    header->setSubtitle(QString());

    auto *previous = new QPushButton(QStringLiteral("\u2039"), header);
    previous->setAccessibleName(tr("Previous period"));
    auto *today = new QPushButton(tr("Today"), header);
    auto *next = new QPushButton(QStringLiteral("\u203A"), header);
    next->setAccessibleName(tr("Next period"));
    m_viewCombo = new QComboBox(header);
    m_viewCombo->setAccessibleName(tr("Calendar view"));
    m_viewCombo->addItem(tr("Day"));
    m_viewCombo->addItem(tr("Week"));
    m_viewCombo->addItem(tr("Month"));
    m_viewCombo->addItem(tr("Agenda"));
    header->addAction(previous);
    header->addAction(today);
    header->addAction(next);
    header->addAction(m_viewCombo);
    layout->addWidget(header);

    m_rangeHint->setWordWrap(true);
    layout->addWidget(m_rangeHint);

    m_views = new QStackedWidget(this);
    m_grid = new WeekGridWidget(m_views);
    auto *gridPage = new QWidget(m_views);
    auto *gridLayout = new QVBoxLayout(gridPage);
    gridLayout->setContentsMargins(0, 0, 0, 0);
    gridLayout->addWidget(m_grid);
    m_views->addWidget(gridPage);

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

    auto *agendaPage = new QWidget(m_views);
    auto *agendaLayout = new QVBoxLayout(agendaPage);
    agendaLayout->setContentsMargins(0, 0, 0, 0);
    m_agenda = new DataTable({tr("Date"), tr("Time"), tr("Title"), tr("Kind"), tr("Duration")},
                             tr("No scheduled entries in this period."), agendaPage);
    agendaLayout->addWidget(m_agenda);
    m_views->addWidget(agendaPage);

    layout->addWidget(m_views, 1);

    connect(previous, &QPushButton::clicked, this, [this] { shiftRange(-1); });
    connect(next, &QPushButton::clicked, this, [this] { shiftRange(1); });
    connect(today, &QPushButton::clicked, this, &CalendarPage::goToToday);
    connect(m_viewCombo, &QComboBox::currentIndexChanged, this, [this](int) { applyView(); });
    connect(m_grid, &WeekGridWidget::focusedDateChanged, this, [this](const QDate &date) {
        if (m_viewCombo->currentIndex() <= 1) {
            m_anchorDate = date;
            updateRangeLabel();
        }
    });
    connect(m_month, &QCalendarWidget::clicked, this, [this](const QDate &date) {
        m_anchorDate = date;
        refresh();
    });

    m_clock = new QTimer(this);
    m_clock->setInterval(60 * 1000);
    connect(m_clock, &QTimer::timeout, this, [this] {
        m_grid->setNow(QDateTime::currentDateTime());
        if (m_anchorDate != QDate::currentDate()
            && m_viewCombo->currentIndex() <= 1
            && m_facade->status().isOpen) {
            refresh();
        }
    });
    m_clock->start();

    applyView();
}

void CalendarPage::refresh()
{
    const auto range = visibleRange();
    m_entries = m_facade->schedule(range.first, range.second);
    m_grid->setEntries(m_entries);
    m_grid->setNow(QDateTime::currentDateTime());

    {
        const QSignalBlocker blocker(m_month);
        m_month->setSelectedDate(m_anchorDate);
    }

    updateRangeLabel();
    updateMonthSummary();
    populateAgenda();
}

void CalendarPage::applyView()
{
    const int index = m_viewCombo->currentIndex();
    if (index <= 1) {
        const QDate start = index == 0 ? m_anchorDate : weekStart();
        m_grid->setDays(start, index == 0 ? 1 : 7);
        m_views->setCurrentIndex(0);
    } else if (index == 2) {
        m_views->setCurrentIndex(1);
    } else {
        m_views->setCurrentIndex(2);
    }
    refresh();
}

void CalendarPage::shiftRange(int direction)
{
    switch (m_viewCombo->currentIndex()) {
    case 0:
        m_anchorDate = m_anchorDate.addDays(direction);
        break;
    case 1:
        m_anchorDate = m_anchorDate.addDays(7 * direction);
        break;
    case 2:
        m_anchorDate = m_anchorDate.addMonths(direction);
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
    switch (m_viewCombo->currentIndex()) {
    case 0:
        return {m_anchorDate, m_anchorDate};
    case 1: {
        const QDate start = weekStart();
        return {start, start.addDays(6)};
    }
    case 2: {
        const QDate first(m_anchorDate.year(), m_anchorDate.month(), 1);
        return {first, first.addMonths(1).addDays(-1)};
    }
    default:
        return {m_anchorDate, m_anchorDate.addDays(6)};
    }
}

void CalendarPage::updateRangeLabel()
{
    const auto range = visibleRange();
    const int count = m_entries.size();
    QString period;
    switch (m_viewCombo->currentIndex()) {
    case 0:
        period = QLocale().toString(range.first, QLocale::LongFormat);
        break;
    case 1:
        period = QStringLiteral("%1 - %2")
                     .arg(QLocale().toString(range.first, QStringLiteral("d MMM")),
                          QLocale().toString(range.second, QStringLiteral("d MMM yyyy")));
        break;
    case 2:
        period = QLocale().toString(range.first, QStringLiteral("MMMM yyyy"));
        break;
    default:
        period = QStringLiteral("%1 - %2")
                     .arg(QLocale().toString(range.first, QStringLiteral("d MMM")),
                          QLocale().toString(range.second, QStringLiteral("d MMM yyyy")));
        break;
    }

    QString countText;
    if (count == 0) {
        countText = tr("No scheduled entries");
    } else if (count == 1) {
        countText = tr("1 scheduled entry");
    } else {
        countText = tr("%1 scheduled entries").arg(count);
    }
    m_rangeHint->setText(QStringLiteral("%1  \u00B7  %2").arg(period, countText));
}

void CalendarPage::updateMonthSummary()
{
    if (m_viewCombo->currentIndex() != 2) {
        return;
    }
    const int count = m_entries.size();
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
    m_agenda->clear();
    QList<ScheduleEntry> sorted = m_entries;
    std::sort(sorted.begin(), sorted.end(), [](const ScheduleEntry &a, const ScheduleEntry &b) {
        if (a.date != b.date) {
            return a.date < b.date;
        }
        return a.start < b.start;
    });

    for (const ScheduleEntry &entry : sorted) {
        QList<QStandardItem *> row;
        row << new QStandardItem(entry.date.isValid() ? QLocale().toString(entry.date, QLocale::ShortFormat) : notAvailable())
            << new QStandardItem(entry.start.isValid() ? formatTime(entry.start) : tr("All day"))
            << new QStandardItem(entry.title)
            << new QStandardItem(entry.kind.isEmpty() ? tr("Unspecified") : entry.kind)
            << new QStandardItem(entry.durationMinutes > 0 ? formatDuration(entry.durationMinutes) : notAvailable());
        for (QStandardItem *item : row) {
            item->setEditable(false);
        }
        m_agenda->model()->appendRow(row);
    }
}

} // namespace equilorien::desktop
