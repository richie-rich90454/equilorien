#include "widgets/SessionPanel.h"

#include <QCheckBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTimeEdit>
#include <QVBoxLayout>

#include "widgets/BarChart.h"
#include "widgets/CommonWidgets.h"

namespace equilorien::desktop {
namespace {

enum ItemRole { IdRole = Qt::UserRole + 1, MinutesRole, LockedRole, ProgressRole };

bool askDateTime(const QString &title, QDate *date, QTime *time, QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *dateEdit = new QDateEdit(*date, &dialog);
    dateEdit->setCalendarPopup(true);
    auto *timeEdit = new QTimeEdit(*time, &dialog);
    form->addRow(QObject::tr("Date"), dateEdit);
    form->addRow(QObject::tr("Start"), timeEdit);
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    *date = dateEdit->date();
    *time = timeEdit->time();
    return true;
}

} // namespace

SessionPanel::SessionPanel(WorkspaceFacade *facade, QWidget *parent)
    : QWidget(parent)
    , m_facade(facade)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *columns = new QHBoxLayout;
    columns->setSpacing(12);

    auto *plannedColumn = new QVBoxLayout;
    auto *plannedTitle = new QLabel(tr("Planned allocations"), this);
    plannedTitle->setObjectName(QStringLiteral("cardTitle"));
    m_planned = new QListWidget(this);
    m_planned->setAccessibleName(tr("Planned sessions"));
    m_planned->setSelectionMode(QAbstractItemView::SingleSelection);
    m_plannedEmpty = new QLabel(tr("No planned sessions in the next seven days."), this);
    m_plannedEmpty->setObjectName(QStringLiteral("pageSubtitle"));
    m_plannedEmpty->setWordWrap(true);
    plannedColumn->addWidget(plannedTitle);
    plannedColumn->addWidget(m_planned, 1);
    plannedColumn->addWidget(m_plannedEmpty);
    columns->addLayout(plannedColumn, 1);

    auto *actualColumn = new QVBoxLayout;
    auto *actualTitle = new QLabel(tr("Recorded history"), this);
    actualTitle->setObjectName(QStringLiteral("cardTitle"));
    m_actual = new QListWidget(this);
    m_actual->setAccessibleName(tr("Recorded sessions"));
    m_actual->setSelectionMode(QAbstractItemView::SingleSelection);
    m_actualEmpty = new QLabel(tr("No sessions have been recorded yet."), this);
    m_actualEmpty->setObjectName(QStringLiteral("pageSubtitle"));
    m_actualEmpty->setWordWrap(true);
    actualColumn->addWidget(actualTitle);
    actualColumn->addWidget(m_actual, 1);
    actualColumn->addWidget(m_actualEmpty);
    columns->addLayout(actualColumn, 1);

    layout->addLayout(columns);

    auto *accuracyTitle = new QLabel(tr("Duration accuracy (planned vs recorded, last 30 days)"), this);
    accuracyTitle->setObjectName(QStringLiteral("cardTitle"));
    layout->addWidget(accuracyTitle);
    m_accuracy = new BarChart(this);
    m_accuracy->setAxisTitles(tr("Responsibility"), tr("Minutes"));
    m_accuracy->setEmptyMessage(tr("No planned or recorded sessions in the last 30 days."));
    layout->addWidget(m_accuracy);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(6);
    m_start = new QPushButton(tr("Start"), this);
    m_pause = new QPushButton(tr("Pause"), this);
    m_extend = new QPushButton(tr("Extend"), this);
    m_editDuration = new QPushButton(tr("Edit duration"), this);
    m_split = new QPushButton(tr("Split remaining"), this);
    m_move = new QPushButton(tr("Move"), this);
    m_lock = new QPushButton(tr("Lock"), this);
    m_recorded = new QPushButton(tr("Edit recorded"), this);
    m_revise = new QPushButton(tr("Request revised plan..."), this);
    for (QPushButton *button :
         {m_start, m_pause, m_extend, m_editDuration, m_split, m_move, m_lock, m_recorded, m_revise}) {
        actions->addWidget(button);
    }
    actions->addStretch(1);
    layout->addLayout(actions);

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("pageSubtitle"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    connect(m_start, &QPushButton::clicked, this, &SessionPanel::startSelected);
    connect(m_pause, &QPushButton::clicked, this, &SessionPanel::pauseRunning);
    connect(m_extend, &QPushButton::clicked, this, &SessionPanel::extendSelected);
    connect(m_editDuration, &QPushButton::clicked, this, &SessionPanel::editDuration);
    connect(m_split, &QPushButton::clicked, this, &SessionPanel::splitSelected);
    connect(m_move, &QPushButton::clicked, this, &SessionPanel::moveSelected);
    connect(m_lock, &QPushButton::clicked, this, &SessionPanel::lockSelected);
    connect(m_recorded, &QPushButton::clicked, this, &SessionPanel::editRecorded);
    connect(m_revise, &QPushButton::clicked, this, &SessionPanel::revisePlan);
    connect(m_planned, &QListWidget::currentRowChanged, this, [this](int) { updateActions(); });
    connect(m_actual, &QListWidget::currentRowChanged, this, [this](int) { updateActions(); });

    refresh();
}

void SessionPanel::refresh()
{
    const QDate today = QDate::currentDate();
    const QList<SessionEntry> sessions = m_facade->sessions(today, today.addDays(7));

    const QString plannedId = m_planned->currentItem() != nullptr
        ? m_planned->currentItem()->data(IdRole).toString()
        : QString();
    const QString actualId = m_actual->currentItem() != nullptr
        ? m_actual->currentItem()->data(IdRole).toString()
        : QString();

    m_planned->clear();
    m_actual->clear();
    for (const SessionEntry &entry : sessions) {
        const QString when = entry.start.isValid()
            ? QStringLiteral("%1 %2").arg(formatDate(entry.date), formatTime(entry.start))
            : formatDate(entry.date);
        if (entry.actual) {
            const QString outcome = entry.outcome.isEmpty() ? tr("recorded") : entry.outcome;
            auto *item = new QListWidgetItem(
                tr("%1 - %2 (%3, %4% done)").arg(entry.title, when, formatDuration(entry.minutes))
                    .arg(static_cast<int>(entry.progress * 100)),
                m_actual);
            item->setData(IdRole, entry.id);
            item->setData(MinutesRole, entry.minutes);
            item->setData(ProgressRole, entry.progress);
            item->setToolTip(tr("Recorded session, outcome: %1").arg(outcome));
            if (entry.id == actualId) {
                m_actual->setCurrentItem(item);
            }
        } else {
            auto *item = new QListWidgetItem(
                tr("%1 - %2 (%3)%4").arg(entry.title, when, formatDuration(entry.minutes),
                                        entry.locked ? tr(" [locked]") : QString()),
                m_planned);
            item->setData(IdRole, entry.id);
            item->setData(MinutesRole, entry.minutes);
            item->setData(LockedRole, entry.locked);
            item->setToolTip(entry.locked ? tr("This entry is locked against changes.")
                                         : tr("Planned allocation."));
            if (entry.id == plannedId) {
                m_planned->setCurrentItem(item);
            }
        }
    }
    m_plannedEmpty->setVisible(m_planned->count() == 0);
    m_actualEmpty->setVisible(m_actual->count() == 0);
    m_planned->setVisible(m_planned->count() > 0);
    m_actual->setVisible(m_actual->count() > 0);

    QStringList accuracyCategories;
    QVector<double> plannedMinutes;
    QVector<double> actualMinutes;
    for (const DurationAccuracyView &entry : m_facade->durationAccuracy()) {
        accuracyCategories << entry.title;
        plannedMinutes << entry.plannedMinutes;
        actualMinutes << entry.actualMinutes;
    }
    m_accuracy->setCategories(accuracyCategories);
    m_accuracy->setSeries({{tr("Planned"), palette().color(QPalette::Mid), plannedMinutes},
                           {tr("Recorded"), palette().color(QPalette::Highlight), actualMinutes}});
    updateActions();
}

void SessionPanel::report(const QString &error)
{
    m_status->setText(error);
    if (error.isEmpty()) {
        m_status->clear();
    }
}

void SessionPanel::updateActions()
{
    const bool canEdit = m_facade->canEdit();
    const bool running = m_facade->hasActiveSession();
    QListWidgetItem *planned = m_planned->currentItem();
    QListWidgetItem *actual = m_actual->currentItem();
    const bool locked = planned != nullptr && planned->data(LockedRole).toBool();

    m_start->setEnabled(canEdit && planned != nullptr && !locked && !running);
    m_start->setToolTip(locked ? tr("This entry is locked.")
                               : (running ? tr("Finish or pause the running session first.")
                                          : (planned == nullptr ? tr("Select a planned session.")
                                                                : tr("Start this planned session."))));
    m_start->setText(running ? tr("Start") : (actual != nullptr ? tr("Resume") : tr("Start")));

    m_pause->setEnabled(canEdit && running);
    m_pause->setToolTip(running ? tr("Record the elapsed time and progress, then pause.")
                                : tr("No session is running."));

    for (QPushButton *button : {m_extend, m_editDuration, m_split, m_move, m_lock}) {
        button->setEnabled(canEdit && planned != nullptr);
    }
    m_lock->setText(locked ? tr("Unlock") : tr("Lock"));
    m_split->setEnabled(canEdit && planned != nullptr && !locked);
    m_split->setToolTip(locked ? tr("Unlock the entry before splitting it.")
                               : tr("Split the remaining work into a second planned entry."));

    m_recorded->setEnabled(canEdit && actual != nullptr);
    m_recorded->setToolTip(actual != nullptr ? tr("Correct the recorded duration or progress.")
                                             : tr("Select a recorded session."));

    m_revise->setEnabled(canEdit && planned != nullptr);
    m_revise->setToolTip(planned == nullptr
                             ? tr("Select a planned session to revise around it.")
                             : tr("Preview a repaired plan after this session needs more time."));

    const QString noWorkspace = canEdit ? QString() : tr("Requires an open, writable workspace.");
    for (QPushButton *button : {m_start, m_pause, m_extend, m_editDuration, m_split, m_move, m_lock, m_recorded}) {
        if (!noWorkspace.isEmpty()) {
            button->setToolTip(noWorkspace);
        }
    }
}

void SessionPanel::startSelected()
{
    QListWidgetItem *item = m_planned->currentItem();
    if (item == nullptr) {
        return;
    }
    report(m_facade->startSession(item->data(IdRole).toString()));
    refresh();
    emit changed();
}

void SessionPanel::pauseRunning()
{
    bool ok = false;
    const double percent = QInputDialog::getDouble(
        this, tr("Pause session"), tr("Progress achieved (%)"), 0.0, 0.0, 100.0, 0, &ok);
    if (!ok) {
        return;
    }
    report(m_facade->pauseActiveSession(percent / 100.0));
    refresh();
    emit changed();
}

void SessionPanel::extendSelected()
{
    QListWidgetItem *item = m_planned->currentItem();
    if (item == nullptr) {
        return;
    }
    bool ok = false;
    const int extra = QInputDialog::getInt(
        this, tr("Extend session"), tr("Additional minutes"), 15, 1, 600, 5, &ok);
    if (!ok) {
        return;
    }
    report(m_facade->extendEntry(item->data(IdRole).toString(), extra));
    refresh();
    emit changed();
}

void SessionPanel::editDuration()
{
    QListWidgetItem *item = m_planned->currentItem();
    if (item == nullptr) {
        return;
    }
    bool ok = false;
    const int minutes = QInputDialog::getInt(
        this, tr("Edit duration"), tr("Planned minutes"), item->data(MinutesRole).toInt(), 1, 24 * 60, 5, &ok);
    if (!ok) {
        return;
    }
    report(m_facade->editEntryDuration(item->data(IdRole).toString(), minutes));
    refresh();
    emit changed();
}

void SessionPanel::splitSelected()
{
    QListWidgetItem *item = m_planned->currentItem();
    if (item == nullptr) {
        return;
    }
    const int total = item->data(MinutesRole).toInt();
    if (total < 2) {
        report(tr("A session shorter than two minutes cannot be split."));
        return;
    }
    bool ok = false;
    const int first = QInputDialog::getInt(
        this, tr("Split remaining work"), tr("Minutes in the first part"), total / 2, 1, total - 1, 5, &ok);
    if (!ok) {
        return;
    }
    report(m_facade->splitRemaining(item->data(IdRole).toString(), first));
    refresh();
    emit changed();
}

void SessionPanel::moveSelected()
{
    QListWidgetItem *item = m_planned->currentItem();
    if (item == nullptr) {
        return;
    }
    QDate date = QDate::currentDate();
    QTime time(9, 0);
    if (!askDateTime(tr("Move session"), &date, &time, this)) {
        return;
    }
    report(m_facade->moveEntry(item->data(IdRole).toString(), date, time));
    refresh();
    emit changed();
}

void SessionPanel::lockSelected()
{
    QListWidgetItem *item = m_planned->currentItem();
    if (item == nullptr) {
        return;
    }
    report(m_facade->lockEntry(item->data(IdRole).toString(), !item->data(LockedRole).toBool()));
    refresh();
    emit changed();
}

void SessionPanel::editRecorded()
{
    QListWidgetItem *item = m_actual->currentItem();
    if (item == nullptr) {
        return;
    }
    bool ok = false;
    const int minutes = QInputDialog::getInt(
        this, tr("Recorded duration"), tr("Minutes"), item->data(MinutesRole).toInt(), 0, 24 * 60, 5, &ok);
    if (!ok) {
        return;
    }
    const double progress = QInputDialog::getDouble(
        this, tr("Recorded progress"), tr("Progress (%)"),
        item->data(ProgressRole).toDouble() * 100.0, 0.0, 100.0, 0, &ok);
    if (!ok) {
        return;
    }
    report(m_facade->recordActualSession(item->data(IdRole).toString(), minutes, progress / 100.0));
    refresh();
    emit changed();
}

void SessionPanel::revisePlan()
{
    QListWidgetItem *item = m_planned->currentItem();
    if (item == nullptr) {
        return;
    }
    bool ok = false;
    const int extra = QInputDialog::getInt(
        this, tr("Request a revised plan"), tr("Additional minutes this session needs"), 15, 1, 600, 5, &ok);
    if (!ok) {
        return;
    }
    const PlanRevisionView view = m_facade->previewPlanRevision(item->data(IdRole).toString(), extra);
    if (!view.available) {
        report(view.reason);
        return;
    }
    if (!view.proposed) {
        QMessageBox::information(
            this, tr("Revised plan"), tr("No change is proposed: %1").arg(view.reason));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Apply the revised plan?"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *header = new QLabel(
        tr("%1\n%2\n\nNothing has been written yet. Choose the changes to apply; the subset is validated again.")
            .arg(view.summary, view.disruption),
        &dialog);
    header->setWordWrap(true);
    layout->addWidget(header);
    QList<QCheckBox *> boxes;
    for (const PlanRevisionChangeView &change : view.changes) {
        auto *box = new QCheckBox(
            tr("%1 %2: %3 - %4 (%5 min)")
                .arg(change.moved ? tr("Move") : tr("Add"), change.title, change.begin, change.end)
                .arg(change.minutes),
            &dialog);
        box->setChecked(true);
        layout->addWidget(box);
        boxes.push_back(box);
    }
    auto *validation = new QLabel(&dialog);
    validation->setWordWrap(true);
    validation->setObjectName(QStringLiteral("pageSubtitle"));
    layout->addWidget(validation);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *cancel = new QPushButton(tr("Cancel"), &dialog);
    auto *apply = new QPushButton(tr("Apply selected"), &dialog);
    apply->setProperty("primary", true);
    buttons->addWidget(cancel);
    buttons->addWidget(apply);
    layout->addLayout(buttons);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(apply, &QPushButton::clicked, &dialog, [&] {
        QList<int> selected;
        for (int index = 0; index < boxes.size(); ++index) {
            if (boxes[index]->isChecked()) {
                selected << view.changes[index].index;
            }
        }
        QString reportText;
        const QString error = m_facade->applyPlanRevisionSubset(selected, &reportText);
        validation->setText(error.isEmpty() ? tr("Applied. %1").arg(reportText) : error + QLatin1Char('\n') + reportText);
        if (!error.isEmpty()) {
            return;
        }
        refresh();
        emit changed();
        dialog.accept();
    });
    dialog.exec();
}

} // namespace equilorien::desktop
