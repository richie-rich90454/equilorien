#include "widgets/ReminderPanel.h"

#include <QComboBox>
#include <QDateTimeEdit>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

#include "widgets/CommonWidgets.h"

namespace equilorien::desktop {
namespace {

enum ReminderRole { IdRole = Qt::UserRole + 1, ResponsibilityRole };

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
    updateActions();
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

} // namespace equilorien::desktop
