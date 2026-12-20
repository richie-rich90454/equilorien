#pragma once

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QTime>

#include "core/WorkspaceFacade.h"

namespace equilorien::desktop {

// Quiet hours, inclusive of the start and exclusive of the end. A window that
// crosses midnight (22:00 - 07:00) is handled as one interval.
struct QuietHours {
    QTime start;
    QTime end;

    bool enabled() const
    {
        return start.isValid() && end.isValid() && start != end;
    }

    bool contains(const QTime &time) const
    {
        if (!enabled() || !time.isValid()) {
            return false;
        }
        if (start < end) {
            return time >= start && time < end;
        }
        return time >= start || time < end;
    }
};

struct DueReminder {
    QString id;
    QString responsibilityId;
    QDateTime remindAt;
};

// Decides which stored reminders are due. The clock is passed in, never read
// from the system, so the behavior is testable and deterministic.
class ReminderEngine {
public:
    static QList<DueReminder> due(const QList<ReminderView> &reminders,
                                  const QDateTime &now,
                                  const QuietHours &quiet,
                                  const QSet<QString> &mutedResponsibilities,
                                  const QSet<QString> &alreadyDelivered)
    {
        QList<DueReminder> result;
        if (!now.isValid()) {
            return result;
        }
        for (const ReminderView &reminder : reminders) {
            if (reminder.status == QLatin1String("completed")) {
                continue;
            }
            if (!reminder.remindAt.isValid() || reminder.remindAt > now) {
                continue;
            }
            if (mutedResponsibilities.contains(reminder.responsibilityId)) {
                continue;
            }
            const QString key = reminder.id + QLatin1Char('|')
                + reminder.remindAt.toString(Qt::ISODate);
            if (alreadyDelivered.contains(key)) {
                continue;
            }
            // During quiet hours nothing is delivered; the reminder stays
            // pending and is delivered once quiet hours end.
            if (quiet.contains(now.time())) {
                continue;
            }
            result.push_back(DueReminder{reminder.id, reminder.responsibilityId, reminder.remindAt});
        }
        return result;
    }
};

} // namespace equilorien::desktop
