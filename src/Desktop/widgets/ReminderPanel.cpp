#include "widgets/ReminderPanel.h"

#include <QComboBox>
#include <QDateTimeEdit>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "widgets/CommonWidgets.h"

namespace equilorien::desktop {
namespace {

enum ReminderRole { IdRole = Qt::UserRole + 1, ResponsibilityRole };
enum FollowUpRole { FollowUpIdRole = Qt::UserRole + 1, FollowUpResponsibilityRole };

} // namespace

ReminderPanel::ReminderPanel(WorkspaceFacade *facade, QWidget *parent)
    : QWidget(parent)
    , m_facade(facade)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *note = new QLabel(
        tr("Reminders are delivered only while Equilorien is running. Nothing is scheduled after you quit."),
        this);
    note->setObjectName(QStringLiteral("pageSubtitle"));
    note->setWordWrap(true);
    layout->addWidget(note);

    m_list = new QListWidget(this);
    m_list->setAccessibleName(tr("Reminders"));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setMaximumHeight(170);
    layout->addWidget(m_list);

    m_empty = new QLabel(tr("No reminders in the next seven days."), this);
    m_empty->setObjectName(QStringLiteral("pageSubtitle"));
    m_empty->setWordWrap(true);
    layout->addWidget(m_empty);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(6);
    m_snooze = new QPushButton(tr("Snooze"), this);
    m_complete = new QPushButton(tr("Mark complete"), this);
    m_open = new QPushButton(tr("Open responsibility"), this);
    m_mute = new QPushButton(tr("Mute"), this);
    actions->addWidget(m_snooze);
    actions->addWidget(m_complete);
    actions->addWidget(m_open);
    actions->addWidget(m_mute);
    actions->addStretch(1);
    layout->addLayout(actions);

    auto *create = new QHBoxLayout;
    create->setSpacing(6);
    m_responsibility = new QComboBox(this);
    m_responsibility->setAccessibleName(tr("Responsibility for the new reminder"));
    m_when = new QDateTimeEdit(QDateTime(QDate::currentDate(), QTime(9, 0)), this);
    m_when->setCalendarPopup(true);
    m_when->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm"));
    m_when->setAccessibleName(tr("Reminder time"));
    m_add = new QPushButton(tr("Add reminder"), this);
    create->addWidget(m_responsibility, 2);
    create->addWidget(m_when, 1);
    create->addWidget(m_add);
    layout->addLayout(create);

    auto *followUpHeading = new QLabel(tr("Follow-ups"), this);
    followUpHeading->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(followUpHeading);

    m_followUpList = new QListWidget(this);
    m_followUpList->setAccessibleName(tr("Follow-ups"));
    m_followUpList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_followUpList->setMaximumHeight(150);
    layout->addWidget(m_followUpList);

    m_followUpEmpty = new QLabel(tr("No open follow-ups."), this);
    m_followUpEmpty->setObjectName(QStringLiteral("pageSubtitle"));
    m_followUpEmpty->setWordWrap(true);
    layout->addWidget(m_followUpEmpty);

    auto *followUpActions = new QHBoxLayout;
    followUpActions->setSpacing(6);
    m_acknowledge = new QPushButton(tr("Acknowledge"), this);
    m_dismiss = new QPushButton(tr("Dismiss"), this);
    m_completeFollowUp = new QPushButton(tr("Complete"), this);
    m_reschedule = new QPushButton(tr("Reschedule"), this);
    followUpActions->addWidget(m_acknowledge);
    followUpActions->addWidget(m_dismiss);
    followUpActions->addWidget(m_completeFollowUp);
    followUpActions->addWidget(m_reschedule);
    followUpActions->addStretch(1);
    layout->addLayout(followUpActions);

    auto *followUpCreate = new QHBoxLayout;
    followUpCreate->setSpacing(6);
    m_followResponsibility = new QComboBox(this);
    m_followResponsibility->setAccessibleName(tr("Responsibility for the new follow-up"));
    m_followWhen = new QDateTimeEdit(QDateTime(QDate::currentDate().addDays(1), QTime(9, 0)), this);
    m_followWhen->setCalendarPopup(true);
    m_followWhen->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm"));
    m_followWhen->setAccessibleName(tr("Follow-up due time"));
    m_followRecurrence = new QComboBox(this);
    m_followRecurrence->setAccessibleName(tr("Follow-up recurrence"));
    m_followRecurrence->addItem(tr("One-off"), QString());
    m_followRecurrence->addItem(tr("Daily"), QStringLiteral("daily"));
    m_followRecurrence->addItem(tr("Weekly"), QStringLiteral("weekly"));
    m_followRecurrence->addItem(tr("Monthly"), QStringLiteral("monthly"));
    m_followInterval = new QSpinBox(this);
    m_followInterval->setRange(1, 52);
    m_followInterval->setValue(1);
    m_followInterval->setAccessibleName(tr("Recurrence interval"));
    m_addFollowUp = new QPushButton(tr("Add follow-up"), this);
    followUpCreate->addWidget(m_followResponsibility, 2);
    followUpCreate->addWidget(m_followWhen, 1);
    followUpCreate->addWidget(m_followRecurrence);
    followUpCreate->addWidget(m_followInterval);
    followUpCreate->addWidget(m_addFollowUp);
    layout->addLayout(followUpCreate);

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("pageSubtitle"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    connect(m_add, &QPushButton::clicked, this, &ReminderPanel::addReminder);
    connect(m_snooze, &QPushButton::clicked, this, &ReminderPanel::snoozeSelected);
    connect(m_complete, &QPushButton::clicked, this, &ReminderPanel::completeSelected);
    connect(m_open, &QPushButton::clicked, this, [this] {
        if (QListWidgetItem *item = m_list->currentItem()) {
            emit openResponsibility(item->data(ResponsibilityRole).toString());
        }
    });
    connect(m_mute, &QPushButton::clicked, this, &ReminderPanel::toggleMute);
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int) { updateActions(); });

    connect(m_addFollowUp, &QPushButton::clicked, this, &ReminderPanel::addFollowUp);
    connect(m_acknowledge, &QPushButton::clicked, this, &ReminderPanel::acknowledgeSelected);
    connect(m_dismiss, &QPushButton::clicked, this, &ReminderPanel::dismissSelected);
    connect(m_completeFollowUp, &QPushButton::clicked, this, &ReminderPanel::completeSelectedFollowUp);
    connect(m_reschedule, &QPushButton::clicked, this, &ReminderPanel::rescheduleSelected);
    connect(m_followUpList, &QListWidget::currentRowChanged, this, [this](int) { updateFollowUpActions(); });

    refresh();
}

void ReminderPanel::refresh()
{
    const QString selectedId = m_list->currentItem() != nullptr
        ? m_list->currentItem()->data(IdRole).toString()
        : QString();
    m_list->clear();
    for (const ReminderView &reminder : m_facade->reminders(QDate::currentDate(),
                                                            QDate::currentDate().addDays(7))) {
        const QString state = reminder.status == QLatin1String("completed")
            ? tr("completed")
            : reminder.status;
        auto *item = new QListWidgetItem(
            tr("%1 - %2 (%3)").arg(reminder.title,
                                  reminder.remindAt.isValid()
                                      ? QLocale().toString(reminder.remindAt, QLocale::ShortFormat)
                                      : notAvailable(),
                                  state),
            m_list);
        item->setData(IdRole, reminder.id);
        item->setData(ResponsibilityRole, reminder.responsibilityId);
        item->setToolTip(reminder.channel.isEmpty() ? QString() : tr("Channel: %1").arg(reminder.channel));
        if (reminder.id == selectedId) {
            m_list->setCurrentItem(item);
        }
    }
    m_empty->setVisible(m_list->count() == 0);
    m_list->setVisible(m_list->count() > 0);

    const QString previous = m_responsibility->currentData().toString();
    m_responsibility->clear();
    for (const ResponsibilitySummary &responsibility : m_facade->responsibilities()) {
        m_responsibility->addItem(responsibility.title, responsibility.id);
    }
    if (!previous.isEmpty()) {
        const int index = m_responsibility->findData(previous);
        if (index >= 0) {
            m_responsibility->setCurrentIndex(index);
        }
    }
    m_add->setEnabled(m_facade->canEdit() && m_responsibility->count() > 0);
    m_add->setToolTip(m_responsibility->count() == 0
            ? tr("Add a responsibility before creating a reminder.")
            : (m_facade->canEdit() ? tr("Store this reminder in the workspace.")
                                   : tr("Requires an open, writable workspace.")));

    const QString selectedFollowUp = m_followUpList->currentItem() != nullptr
        ? m_followUpList->currentItem()->data(FollowUpIdRole).toString()
        : QString();
    m_followUpList->clear();
    for (const FollowUpView &followUp : m_facade->openFollowUps()) {
        QString detail = tr("%1 - %2 (%3)")
                             .arg(followUp.title,
                                  QLocale().toString(followUp.dueAt, QLocale::ShortFormat),
                                  followUp.state);
        if (!followUp.recurrence.isEmpty()) {
            detail += followUp.recurrenceInterval > 1
                ? tr(", every %1 %2").arg(followUp.recurrenceInterval).arg(followUp.recurrence)
                : tr(", %1").arg(followUp.recurrence);
        }
        if (followUp.overdue) {
            detail += tr(" - overdue");
        }
        auto *item = new QListWidgetItem(detail, m_followUpList);
        item->setData(FollowUpIdRole, followUp.id);
        item->setData(FollowUpResponsibilityRole, followUp.responsibilityId);
        item->setData(Qt::UserRole + 2, followUp.state);
        if (followUp.id == selectedFollowUp) {
            m_followUpList->setCurrentItem(item);
        }
    }
    m_followUpEmpty->setVisible(m_followUpList->count() == 0);
    m_followUpList->setVisible(m_followUpList->count() > 0);

    const QString previousFollow = m_followResponsibility->currentData().toString();
    m_followResponsibility->clear();
    for (const ResponsibilitySummary &responsibility : m_facade->responsibilities()) {
        m_followResponsibility->addItem(responsibility.title, responsibility.id);
    }
    if (!previousFollow.isEmpty()) {
        const int index = m_followResponsibility->findData(previousFollow);
        if (index >= 0) {
            m_followResponsibility->setCurrentIndex(index);
        }
    }
    m_addFollowUp->setEnabled(m_facade->canEdit() && m_followResponsibility->count() > 0);

    updateActions();
    updateFollowUpActions();
}

void ReminderPanel::updateActions()
{
    QListWidgetItem *item = m_list->currentItem();
    const QString responsibilityId =
        item != nullptr ? item->data(ResponsibilityRole).toString() : QString();
    const bool hasReminder = item != nullptr;
    const bool canEdit = m_facade->canEdit();

    m_snooze->setEnabled(canEdit && hasReminder);
    m_complete->setEnabled(canEdit && hasReminder);
    m_open->setEnabled(hasReminder && !responsibilityId.isEmpty());
    m_open->setToolTip(responsibilityId.isEmpty() ? tr("This reminder belongs to a calendar event.")
                                                 : tr("Open the related responsibility."));
    m_mute->setEnabled(canEdit && !responsibilityId.isEmpty());
    m_mute->setText(hasReminder && !responsibilityId.isEmpty()
                        && !m_facade->responsibilityRemindersEnabled(responsibilityId)
                    ? tr("Unmute")
                    : tr("Mute"));
}

void ReminderPanel::report(const QString &message)
{
    m_status->setText(message);
}

void ReminderPanel::addReminder()
{
    if (m_responsibility->currentData().toString().isEmpty()) {
        return;
    }
    report(m_facade->createReminder(m_responsibility->currentData().toString(), m_when->dateTime()));
    refresh();
    emit changed();
}

void ReminderPanel::snoozeSelected()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item == nullptr) {
        return;
    }
    bool ok = false;
    const QString choice = QInputDialog::getItem(
        this, tr("Snooze"), tr("Snooze for"), {tr("10 minutes"), tr("30 minutes"), tr("1 hour"), tr("1 day")},
        0, false, &ok);
    if (!ok) {
        return;
    }
    int minutes = 10;
    if (choice == tr("30 minutes")) {
        minutes = 30;
    } else if (choice == tr("1 hour")) {
        minutes = 60;
    } else if (choice == tr("1 day")) {
        minutes = 24 * 60;
    }
    report(m_facade->snoozeReminder(item->data(IdRole).toString(), minutes));
    refresh();
    emit changed();
}

void ReminderPanel::completeSelected()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item == nullptr) {
        return;
    }
    report(m_facade->completeReminder(item->data(IdRole).toString()));
    refresh();
    emit changed();
}

void ReminderPanel::toggleMute()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item == nullptr) {
        return;
    }
    const QString responsibilityId = item->data(ResponsibilityRole).toString();
    if (responsibilityId.isEmpty()) {
        return;
    }
    const bool enabled = m_facade->responsibilityRemindersEnabled(responsibilityId);
    report(m_facade->setResponsibilityRemindersEnabled(responsibilityId, !enabled));
    refresh();
    emit changed();
}

void ReminderPanel::updateFollowUpActions()
{
    QListWidgetItem *item = m_followUpList->currentItem();
    const bool selected = item != nullptr;
    const bool canEdit = m_facade->canEdit();
    const QString state = item != nullptr ? item->data(Qt::UserRole + 2).toString() : QString();

    m_acknowledge->setEnabled(canEdit && selected && state != QLatin1String("acknowledged"));
    m_dismiss->setEnabled(canEdit && selected);
    m_completeFollowUp->setEnabled(canEdit && selected);
    m_reschedule->setEnabled(canEdit && selected);
    m_acknowledge->setToolTip(selected ? tr("Mark that you have seen this follow-up.")
                                      : tr("Select a follow-up first."));
    m_reschedule->setToolTip(tr("Move the due time and return the follow-up to pending."));
}

void ReminderPanel::addFollowUp()
{
    if (m_followResponsibility->currentData().toString().isEmpty()) {
        return;
    }
    report(m_facade->createFollowUp(m_followResponsibility->currentData().toString(), QString(),
                                    m_followWhen->dateTime(),
                                    m_followRecurrence->currentData().toString(),
                                    m_followInterval->value()));
    refresh();
    emit changed();
}

void ReminderPanel::acknowledgeSelected()
{
    QListWidgetItem *item = m_followUpList->currentItem();
    if (item == nullptr) {
        return;
    }
    report(m_facade->acknowledgeFollowUp(item->data(FollowUpIdRole).toString()));
    refresh();
    emit changed();
}

void ReminderPanel::dismissSelected()
{
    QListWidgetItem *item = m_followUpList->currentItem();
    if (item == nullptr) {
        return;
    }
    report(m_facade->dismissFollowUp(item->data(FollowUpIdRole).toString()));
    refresh();
    emit changed();
}

void ReminderPanel::completeSelectedFollowUp()
{
    QListWidgetItem *item = m_followUpList->currentItem();
    if (item == nullptr) {
        return;
    }
    report(m_facade->completeFollowUp(item->data(FollowUpIdRole).toString()));
    refresh();
    emit changed();
}

void ReminderPanel::rescheduleSelected()
{
    QListWidgetItem *item = m_followUpList->currentItem();
    if (item == nullptr) {
        return;
    }
    bool ok = false;
    const QString choice = QInputDialog::getItem(
        this, tr("Reschedule follow-up"), tr("New due time"),
        {tr("In 1 hour"), tr("Tomorrow"), tr("In 1 week")}, 0, false, &ok);
    if (!ok) {
        return;
    }
    QDateTime due;
    if (choice == tr("In 1 hour")) {
        due = QDateTime::currentDateTime().addSecs(3600);
    } else if (choice == tr("Tomorrow")) {
        due = QDateTime(QDate::currentDate().addDays(1), QTime(9, 0));
    } else {
        due = QDateTime::currentDateTime().addDays(7);
    }
    report(m_facade->rescheduleFollowUp(item->data(FollowUpIdRole).toString(), due));
    refresh();
    emit changed();
}

} // namespace equilorien::desktop
