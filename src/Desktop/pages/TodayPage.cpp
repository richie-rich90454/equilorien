#include "pages/TodayPage.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "widgets/BarChart.h"
#include "widgets/ReminderPanel.h"
#include "widgets/SessionPanel.h"

namespace equilorien::desktop {
namespace {

int minutesOfDay(const QTime &time)
{
    return time.hour() * 60 + time.minute();
}

int busyMinutesUntilMidnight(const QList<ScheduleEntry> &entries, const QDateTime &now)
{
    const QDate today = now.date();
    const int nowMinutes = minutesOfDay(now.time());
    QList<QPair<int, int>> intervals;
    for (const ScheduleEntry &entry : entries) {
        if (entry.date != today || !entry.start.isValid() || entry.durationMinutes <= 0) {
            continue;
        }
        const int start = std::max(nowMinutes, minutesOfDay(entry.start));
        const int end = std::min(24 * 60, minutesOfDay(entry.start) + entry.durationMinutes);
        if (end > start) {
            intervals.append({start, end});
        }
    }
    std::sort(intervals.begin(), intervals.end());
    int total = 0;
    int currentStart = -1;
    int currentEnd = -1;
    for (const auto &interval : intervals) {
        if (interval.first > currentEnd) {
            if (currentEnd > currentStart) {
                total += currentEnd - currentStart;
            }
            currentStart = interval.first;
            currentEnd = interval.second;
        } else {
            currentEnd = std::max(currentEnd, interval.second);
        }
    }
    if (currentEnd > currentStart) {
        total += currentEnd - currentStart;
    }
    return total;
}

QString timeRange(const ScheduleEntry &entry)
{
    if (!entry.start.isValid()) {
        return QCoreApplication::translate("TodayPage", "All day");
    }
    const QTime end = entry.start.addSecs(std::max(0, entry.durationMinutes) * 60);
    if (entry.durationMinutes > 0) {
        return QStringLiteral("%1 - %2").arg(formatTime(entry.start), formatTime(end));
    }
    return formatTime(entry.start);
}

} // namespace

TodayPage::TodayPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(16);

    auto *header = new PageHeader(tr("Today"),
                                 QLocale().toString(QDate::currentDate(), QLocale::LongFormat),
                                 this);
    auto *refreshButton = new QPushButton(tr("Refresh"), header);
    connect(refreshButton, &QPushButton::clicked, this, &TodayPage::refresh);
    header->addAction(refreshButton);
    layout->addWidget(header);

    auto *metrics = new QGridLayout;
    metrics->setHorizontalSpacing(10);
    metrics->setVerticalSpacing(10);
    m_nowMetric = new MetricDisplay(tr("Now"), this);
    m_nextMetric = new MetricDisplay(tr("Next"), this);
    m_usableMetric = new MetricDisplay(tr("Usable time remaining"), this);
    m_dueMetric = new MetricDisplay(tr("Due soon"), this);
    metrics->addWidget(m_nowMetric, 0, 0);
    metrics->addWidget(m_nextMetric, 0, 1);
    metrics->addWidget(m_usableMetric, 0, 2);
    metrics->addWidget(m_dueMetric, 0, 3);
    layout->addLayout(metrics);

    auto *cards = new QGridLayout;
    cards->setHorizontalSpacing(12);
    cards->setVerticalSpacing(12);

    auto *nowCard = new SectionCard(tr("Right now"), this);
    m_nowLabel = new QLabel(tr("No schedule loaded."), nowCard);
    m_nowLabel->setWordWrap(true);
    m_nextLabel = new QLabel(nowCard);
    m_nextLabel->setWordWrap(true);
    nowCard->contentLayout()->addWidget(m_nowLabel);
    nowCard->contentLayout()->addWidget(m_nextLabel);
    cards->addWidget(nowCard, 0, 0);

    auto *realismCard = new SectionCard(tr("Plan realism"), this);
    realismCard->setSubtitle(tr("A simple load check against the time left today, not an optimizer result."));
    m_realismBar = new QProgressBar(realismCard);
    m_realismBar->setRange(0, 100);
    m_realismBar->setValue(0);
    m_realismLabel = new QLabel(tr("No plan to assess."), realismCard);
    m_realismLabel->setWordWrap(true);
    realismCard->contentLayout()->addWidget(m_realismBar);
    realismCard->contentLayout()->addWidget(m_realismLabel);
    cards->addWidget(realismCard, 0, 1);

    auto *dueCard = new SectionCard(tr("Due soon"), this);
    m_dueList = new QListWidget(dueCard);
    m_dueList->setSelectionMode(QAbstractItemView::NoSelection);
    m_dueList->setFocusPolicy(Qt::NoFocus);
    m_dueList->setMaximumHeight(130);
    m_dueEmpty = new QLabel(dueCard);
    m_dueEmpty->setWordWrap(true);
    dueCard->contentLayout()->addWidget(m_dueList);
    dueCard->contentLayout()->addWidget(m_dueEmpty);
    cards->addWidget(dueCard, 1, 0);

    auto *workloadCard = new SectionCard(tr("Workload distribution"), this);
    workloadCard->setSubtitle(tr("Planned minutes per responsibility over the next seven days."));
    m_workloadChart = new BarChart(workloadCard);
    m_workloadChart->setAxisTitles(tr("Responsibility"), tr("Minutes"));
    m_workloadChart->setEmptyMessage(tr("No planned sessions in the next seven days."));
    workloadCard->contentLayout()->addWidget(m_workloadChart);
    cards->addWidget(workloadCard, 2, 0, 1, 2);

    auto *actionCard = new SectionCard(tr("Recommended next action"), this);
    m_recommendation = new QLabel(actionCard);
    m_recommendation->setWordWrap(true);
    auto *actions = new QHBoxLayout;
    m_startButton = new QPushButton(tr("Start"), actionCard);
    m_startButton->setProperty("primary", true);
    m_deferButton = new QPushButton(tr("Defer"), actionCard);
    m_startButton->setEnabled(false);
    m_deferButton->setEnabled(false);
    connect(m_startButton, &QPushButton::clicked, this, [this] {
        const QString error = m_facade->hasActiveSession()
            ? m_facade->finishActiveSession()
            : m_facade->startSession(m_recommendedEntryId);
        if (!error.isEmpty()) {
            m_recommendation->setText(error);
        }
        refresh();
    });
    connect(m_deferButton, &QPushButton::clicked, this, [this] {
        if (m_recommendedEntryId.isEmpty()) {
            return;
        }
        if (const QString error = m_facade->deferEntry(m_recommendedEntryId); !error.isEmpty()) {
            m_recommendation->setText(error);
        }
        refresh();
    });
    actions->addWidget(m_startButton);
    actions->addWidget(m_deferButton);
    actions->addStretch(1);
    m_recommendationWhy = new QLabel(actionCard);
    m_recommendationWhy->setWordWrap(true);
    m_recommendationWhy->setObjectName(QStringLiteral("pageSubtitle"));
    m_recommendationAlternatives = new QLabel(actionCard);
    m_recommendationAlternatives->setWordWrap(true);
    m_recommendationAlternatives->setObjectName(QStringLiteral("pageSubtitle"));
    m_recommendationThreats = new QLabel(actionCard);
    m_recommendationThreats->setWordWrap(true);
    m_recommendationThreats->setObjectName(QStringLiteral("pageSubtitle"));
    actionCard->contentLayout()->addWidget(m_recommendation);
    actionCard->contentLayout()->addWidget(m_recommendationWhy);
    actionCard->contentLayout()->addWidget(m_recommendationAlternatives);
    actionCard->contentLayout()->addWidget(m_recommendationThreats);
    actionCard->contentLayout()->addLayout(actions);
    cards->addWidget(actionCard, 1, 1);

    layout->addLayout(cards, 1);

    auto *sessionCard = new SectionCard(tr("Sessions"), this);
    sessionCard->setSubtitle(tr("Planned allocations are separate from the recorded history of what actually happened."));
    m_sessions = new SessionPanel(m_facade, sessionCard);
    connect(m_sessions, &SessionPanel::changed, this, &TodayPage::refresh);
    sessionCard->contentLayout()->addWidget(m_sessions);
    layout->addWidget(sessionCard);

    auto *reminderCard = new SectionCard(tr("Reminders"), this);
    m_reminders = new ReminderPanel(m_facade, reminderCard);
    connect(m_reminders, &ReminderPanel::openResponsibility, this, &TodayPage::openResponsibilityRequested);
    connect(m_reminders, &ReminderPanel::changed, m_sessions, &SessionPanel::refresh);
    reminderCard->contentLayout()->addWidget(m_reminders);
    layout->addWidget(reminderCard);

    layout->addStretch(0);

    m_clock = new QTimer(this);
    m_clock->setInterval(30 * 1000);
    connect(m_clock, &QTimer::timeout, this, &TodayPage::updateDerived);
    m_clock->start();

    refresh();
}

void TodayPage::refresh()
{
    m_entries = m_facade->schedule(QDate::currentDate(), QDate::currentDate().addDays(7));
    m_responsibilities = m_facade->responsibilities();
    updateDerived();
    updateDueList();
    if (m_sessions != nullptr) {
        m_sessions->refresh();
    }
    if (m_reminders != nullptr) {
        m_reminders->refresh();
    }
}

void TodayPage::updateDerived()
{
    const QDateTime now = QDateTime::currentDateTime();
    const WorkspaceStatus status = m_facade->status();
    const int nowMinutes = minutesOfDay(now.time());

    // Real workload: only planned sessions with a known duration are summed.
    QMap<QString, int> workload;
    for (const ScheduleEntry &entry : m_entries) {
        if (entry.kind == QLatin1String("planned session") && entry.durationMinutes > 0) {
            workload[entry.title] += entry.durationMinutes;
        }
    }
    std::vector<QPair<int, QString>> rankedWorkload;
    rankedWorkload.reserve(static_cast<std::size_t>(workload.size()));
    for (auto it = workload.constBegin(); it != workload.constEnd(); ++it) {
        rankedWorkload.emplace_back(it.value(), it.key());
    }
    std::sort(rankedWorkload.begin(), rankedWorkload.end(), [](const auto &left, const auto &right) {
        return left.first > right.first;
    });
    QStringList workloadCategories;
    QVector<double> workloadValues;
    for (std::size_t index = 0; index < rankedWorkload.size() && index < 8; ++index) {
        workloadCategories << rankedWorkload[index].second;
        workloadValues << rankedWorkload[index].first;
    }
    m_workloadChart->setCategories(workloadCategories);
    m_workloadChart->setSeries({{tr("Planned minutes"), palette().color(QPalette::Highlight), workloadValues}});
    m_workloadChart->setEmptyMessage(status.isOpen
        ? tr("No planned sessions in the next seven days.")
        : tr("Open a workspace to see the workload."));

    const ScheduleEntry *current = nullptr;
    const ScheduleEntry *next = nullptr;
    QDateTime nextStart;
    const QStringList deferred = m_facade->deferredEntries(now.date());
    for (const ScheduleEntry &entry : m_entries) {
        if (!entry.start.isValid() || entry.durationMinutes <= 0) {
            continue;
        }
        if (deferred.contains(entry.id)) {
            continue;
        }
        const QDateTime start(entry.date, entry.start);
        const QDateTime end = start.addSecs(entry.durationMinutes * 60);
        if (start <= now && now < end) {
            current = &entry;
        }
        if (start > now && (!nextStart.isValid() || start < nextStart)) {
            nextStart = start;
            next = &entry;
        }
    }

    if (current != nullptr) {
        m_nowMetric->setValue(current->title, timeRange(*current));
        m_nowLabel->setText(tr("Now: %1 (%2)").arg(current->title, timeRange(*current)));
    } else {
        m_nowMetric->setUnavailable(tr("No current entry."));
        m_nowLabel->setText(status.isOpen ? tr("Nothing is scheduled right now.")
                                          : tr("Open a workspace to see what you are doing now."));
    }

    if (next != nullptr) {
        m_nextMetric->setValue(next->title, timeRange(*next));
        m_nextLabel->setText(tr("Next: %1 at %2").arg(next->title, formatTime(next->start)));
    } else {
        m_nextMetric->setUnavailable(tr("Nothing scheduled ahead."));
        m_nextLabel->setText(status.isOpen ? tr("Nothing else is scheduled in the next seven days.")
                                           : tr("Open a workspace to see what comes next."));
    }

    if (!status.isOpen) {
        m_usableMetric->setUnavailable(tr("Needs an open workspace."));
        m_dueMetric->setUnavailable(tr("Needs an open workspace."));
        m_realismBar->setValue(0);
        m_realismLabel->setText(tr("No plan to assess."));
    } else {
        const int remaining = std::max(0, 24 * 60 - nowMinutes);
        const int busy = busyMinutesUntilMidnight(m_entries, now);
        const int free = std::max(0, remaining - busy);
        m_usableMetric->setValue(formatDuration(free),
                                 m_entries.isEmpty()
                                     ? tr("No scheduled entries; assumes the rest of the day is free.")
                                     : tr("Remaining time today minus scheduled entries."));

        int due = 0;
        for (const ResponsibilitySummary &item : m_responsibilities) {
            if (item.dueDate.isValid() && item.dueDate >= now.date()
                && item.dueDate <= now.date().addDays(7)) {
                ++due;
            }
        }
        m_dueMetric->setValue(QString::number(due), tr("Within seven days."));

        const int scheduledAhead = busy;
        const int load = remaining > 0 ? static_cast<int>(100.0 * scheduledAhead / remaining) : 0;
        m_realismBar->setValue(std::clamp(load, 0, 100));
        if (m_entries.isEmpty()) {
            m_realismLabel->setText(tr("No scheduled entries, so there is nothing to assess."));
        } else if (scheduledAhead > remaining) {
            m_realismLabel->setText(tr("Overloaded: the remaining schedule is longer than the time left today."));
        } else if (load >= 80) {
            m_realismLabel->setText(tr("Tight: most of the remaining time is scheduled."));
        } else {
            m_realismLabel->setText(tr("Realistic: there is slack in the remaining day."));
        }
    }

    m_recommendedEntryId.clear();
    m_recommendedEntryKind.clear();
    m_recommendationWhy->clear();
    m_recommendationAlternatives->clear();
    m_recommendationThreats->clear();
    if (m_facade->hasActiveSession()) {
        m_startButton->setText(tr("Finish"));
        m_startButton->setEnabled(m_facade->canEdit());
        m_startButton->setToolTip(tr("Finish the running session and record its actual duration."));
        m_deferButton->setEnabled(false);
        m_deferButton->setToolTip(tr("A running session cannot be deferred."));
        m_recommendation->setText(
            tr("Session in progress since %1.")
                .arg(m_facade->activeSessionStartedAt().isValid()
                         ? formatTime(m_facade->activeSessionStartedAt().time())
                         : tr("an unknown time")));
    } else {
        m_startButton->setText(tr("Start"));

        // The decision engine ranks the candidate actions first. The calendar
        // entry and the nearest due date are only fallbacks when it has no
        // usable comparison, and its rationale is shown, not reconstructed.
        const TodayRecommendationView engine = m_facade->todayRecommendation();
        QString targetTitle;
        QString targetWhen;
        if (engine.available) {
            m_recommendedEntryId = engine.responsibilityId;
            m_recommendedEntryKind = QStringLiteral("responsibility");
            targetTitle = engine.title;
            targetWhen = tr("chosen by the decision engine");
            m_recommendationWhy->setText(engine.rationale);
            if (!engine.alternatives.isEmpty()) {
                m_recommendationAlternatives->setText(
                    tr("Alternatives: %1").arg(engine.alternatives.join(QStringLiteral("; "))));
            }
            if (!engine.threatened.isEmpty()) {
                m_recommendationThreats->setText(
                    tr("Threatened if this overruns: %1").arg(engine.threatened.join(QStringLiteral("; "))));
            }
        } else if (current != nullptr) {
            m_recommendedEntryId = current->id;
            m_recommendedEntryKind = current->kind;
            targetTitle = current->title;
            targetWhen = timeRange(*current);
            m_recommendationWhy->setText(engine.status);
        } else if (next != nullptr) {
            m_recommendedEntryId = next->id;
            m_recommendedEntryKind = next->kind;
            targetTitle = next->title;
            targetWhen = formatTime(next->start);
            m_recommendationWhy->setText(engine.status);
        } else {
            const ResponsibilitySummary *nearest = nullptr;
            for (const ResponsibilitySummary &item : m_responsibilities) {
                if (!item.dueDate.isValid() || item.dueDate < now.date()) {
                    continue;
                }
                if (nearest == nullptr || item.dueDate < nearest->dueDate) {
                    nearest = &item;
                }
            }
            if (nearest != nullptr) {
                m_recommendedEntryId = nearest->id;
                m_recommendedEntryKind = QStringLiteral("responsibility");
                targetTitle = nearest->title;
                targetWhen = formatDate(nearest->dueDate);
            }
            m_recommendationWhy->setText(engine.status);
        }

        const bool startable = !m_recommendedEntryId.isEmpty() && m_facade->canEdit()
            && m_recommendedEntryKind != QLatin1String("event")
            && m_recommendedEntryKind != QLatin1String("all-day")
            && m_recommendedEntryKind != QLatin1String("actual session");
        m_startButton->setEnabled(startable);
        m_startButton->setToolTip(startable
            ? tr("Start a real session and record its actual duration.")
            : tr("Only responsibilities and planned sessions can be started."));
        m_deferButton->setEnabled(next != nullptr && m_facade->canEdit());
        m_deferButton->setToolTip(
            tr("Postpone this entry for the rest of the day without changing the plan."));

        if (!m_recommendedEntryId.isEmpty()) {
            m_recommendation->setText(tr("Start %1 (%2).").arg(targetTitle, targetWhen));
        } else {
            m_recommendation->setText(status.isOpen
                ? tr("Nothing scheduled or due to recommend.")
                : tr("Open a workspace to receive a recommendation."));
        }
    }
}

void TodayPage::updateDueList()
{
    m_dueList->clear();
    const QDate today = QDate::currentDate();
    for (const ResponsibilitySummary &item : m_responsibilities) {
        if (!item.dueDate.isValid() || item.dueDate < today || item.dueDate > today.addDays(7)) {
            continue;
        }
        const QString label = item.dueDate == today
            ? tr("%1 - due today").arg(item.title)
            : tr("%1 - %2").arg(item.title, formatDate(item.dueDate));
        m_dueList->addItem(label);
    }
    const bool empty = m_dueList->count() == 0;
    m_dueList->setVisible(!empty);
    m_dueEmpty->setText(m_facade->status().isOpen
        ? tr("No responsibilities are due in the next seven days.")
        : tr("Open a workspace to see what is due."));
    m_dueEmpty->setVisible(empty);
}

} // namespace equilorien::desktop
