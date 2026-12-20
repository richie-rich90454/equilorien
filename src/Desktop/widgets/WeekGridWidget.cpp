#include "widgets/WeekGridWidget.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>

#include <algorithm>
#include <cmath>
#include <optional>

namespace equilorien::desktop {
namespace {

constexpr double kGutter = 56.0;
constexpr double kHeader = 48.0;
constexpr double kRight = 10.0;
constexpr double kBottom = 10.0;
constexpr int kMinutesPerDay = 24 * 60;

QString dayHeader(const QDate &date, bool isToday)
{
    if (isToday) {
        return QCoreApplication::translate("WeekGridWidget", "Today %1").arg(date.day());
    }
    return QLocale().toString(date, QStringLiteral("ddd d"));
}

} // namespace

WeekGridWidget::WeekGridWidget(QWidget *parent)
    : QWidget(parent)
    , m_now(QDateTime::currentDateTime())
    , m_focusDate(m_now.date())
{
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(QCoreApplication::translate("WeekGridWidget", "Calendar time grid"));
    setAccessibleDescription(QCoreApplication::translate(
        "WeekGridWidget", "Use the arrow keys to move between days and times."));
    m_startDate = m_now.date().addDays(-(m_now.date().dayOfWeek() - 1));
}

void WeekGridWidget::setDays(const QDate &startDate, int dayCount)
{
    m_startDate = startDate.isValid() ? startDate : QDate::currentDate();
    m_dayCount = std::clamp(dayCount, 1, 7);
    if (!m_focusDate.isValid() || m_focusDate < m_startDate
        || m_focusDate >= m_startDate.addDays(m_dayCount)) {
        m_focusDate = m_startDate;
    }
    update();
}

void WeekGridWidget::setEntries(const QList<ScheduleEntry> &entries)
{
    m_entries = entries;
    update();
}

void WeekGridWidget::setNow(const QDateTime &now)
{
    if (!now.isValid()) {
        return;
    }
    m_now = now;
    update();
}

void WeekGridWidget::goToToday()
{
    const QDate today = QDate::currentDate();
    if (today < m_startDate || today >= m_startDate.addDays(m_dayCount)) {
        setDays(today.addDays(-(today.dayOfWeek() - 1)), m_dayCount);
    }
    m_focusDate = today;
    m_focusMinutes = QTime::currentTime().hour() * 60 + QTime::currentTime().minute();
    announceFocus();
    setFocus(Qt::OtherFocusReason);
}

QDate WeekGridWidget::focusedDate() const
{
    return m_focusDate;
}

int WeekGridWidget::focusedMinutes() const
{
    return m_focusMinutes;
}

QSize WeekGridWidget::sizeHint() const
{
    return {780, 620};
}

QSize WeekGridWidget::minimumSizeHint() const
{
    return {420, 320};
}

QRectF WeekGridWidget::headerRect() const
{
    return QRectF(kGutter, 0, std::max(1.0, width() - kGutter - kRight), kHeader);
}

QRectF WeekGridWidget::gridRect() const
{
    return QRectF(kGutter, kHeader, std::max(1.0, width() - kGutter - kRight),
                  std::max(1.0, height() - kHeader - kBottom));
}

int WeekGridWidget::minutesAt(double y) const
{
    const QRectF grid = gridRect();
    if (grid.height() <= 0) {
        return 0;
    }
    const double fraction = std::clamp((y - grid.top()) / grid.height(), 0.0, 1.0);
    return std::clamp(static_cast<int>(fraction * kMinutesPerDay), 0, kMinutesPerDay - 1);
}

double WeekGridWidget::yForMinutes(int minutes) const
{
    const QRectF grid = gridRect();
    return grid.top() + (static_cast<double>(std::clamp(minutes, 0, kMinutesPerDay)) / kMinutesPerDay) * grid.height();
}

int WeekGridWidget::dayAt(double x) const
{
    const QRectF grid = gridRect();
    if (grid.width() <= 0) {
        return 0;
    }
    const int day = static_cast<int>((x - grid.left()) / (grid.width() / m_dayCount));
    return std::clamp(day, 0, m_dayCount - 1);
}

std::optional<QRectF> WeekGridWidget::entryRect(const ScheduleEntry &entry) const
{
    if (!entry.date.isValid() || !entry.start.isValid()
        || entry.date < m_startDate
        || entry.date >= m_startDate.addDays(m_dayCount)) {
        return std::nullopt;
    }
    const QRectF grid = gridRect();
    const double columnWidth = grid.width() / m_dayCount;
    const int day = m_startDate.daysTo(entry.date);
    const QRectF column(grid.left() + day * columnWidth + 2, grid.top(),
                        std::max(1.0, columnWidth - 4), grid.height());
    const int startMinutes = entry.start.hour() * 60 + entry.start.minute();
    const double top = yForMinutes(startMinutes);
    const double height = entry.durationMinutes > 0
        ? std::max(14.0, (entry.durationMinutes / static_cast<double>(kMinutesPerDay)) * grid.height())
        : 14.0;
    QRectF block(column.left(), top, column.width(), height);
    if (!block.intersects(grid)) {
        return std::nullopt;
    }
    return block.intersected(grid.adjusted(0, 0, 0, -1));
}

void WeekGridWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QRectF header = headerRect();
    const QRectF grid = gridRect();
    const QColor border = palette().color(QPalette::Mid);
    const QColor text = palette().color(QPalette::WindowText);
    const QColor muted = palette().color(QPalette::PlaceholderText);
    const QColor accent = palette().color(QPalette::Highlight);
    const QColor base = palette().color(QPalette::Base);

    const double columnWidth = grid.width() / m_dayCount;
    const QDate today = QDate::currentDate();

    // Column backgrounds and headers.
    for (int day = 0; day < m_dayCount; ++day) {
        const QDate date = m_startDate.addDays(day);
        const QRectF column(grid.left() + day * columnWidth, grid.top(), columnWidth, grid.height());
        if (date == today) {
            QColor tint = accent;
            tint.setAlpha(14);
            painter.fillRect(column, tint);
        }
        if (day > 0) {
            painter.setPen(QPen(border, 1.0));
            painter.drawLine(column.topLeft(), column.bottomLeft());
        }

        painter.setPen(date == today ? accent : text);
        QFont headerFont = font();
        headerFont.setBold(date == today);
        painter.setFont(headerFont);
        painter.drawText(QRectF(column.left(), header.top(), columnWidth, header.height()),
                         Qt::AlignCenter, dayHeader(date, date == today));
        painter.setFont(font());
    }

    painter.setPen(QPen(border, 1.0));
    painter.drawLine(QPointF(header.left(), header.bottom()), QPointF(header.right(), header.bottom()));

    // Hour lines and gutter labels.
    const QFont small = [this] {
        QFont f = font();
        f.setPointSizeF(std::max(7.0, f.pointSizeF() - 1.5));
        return f;
    }();
    painter.setFont(small);
    for (int hour = 0; hour <= 24; ++hour) {
        const double y = grid.top() + (hour / 24.0) * grid.height();
        painter.setPen(QPen(border, hour % 6 == 0 ? 1.0 : 0.6,
                            hour % 6 == 0 ? Qt::SolidLine : Qt::DotLine));
        painter.drawLine(QPointF(grid.left(), y), QPointF(grid.right(), y));
        if (hour < 24) {
            painter.setPen(muted);
            painter.drawText(QRectF(0, y - 7, kGutter - 8, 14),
                             Qt::AlignRight | Qt::AlignVCenter,
                             QLocale().toString(QTime(hour, 0), QLocale::ShortFormat));
        }
    }
    painter.setFont(font());

    // Entries, clipped to the day they belong to.
    for (const ScheduleEntry &entry : m_entries) {
        const std::optional<QRectF> maybeBlock = entryRect(entry);
        if (!maybeBlock) {
            continue;
        }
        const QRectF block = *maybeBlock;

        QColor fill = accent;
        fill.setAlpha(entry.locked ? 22 : 38);
        QColor edge = accent;
        edge.setAlpha(entry.locked ? 200 : 150);
        painter.setPen(QPen(edge, entry.locked ? 1.6 : 1.0, entry.locked ? Qt::DashLine : Qt::SolidLine));
        painter.setBrush(fill);
        painter.drawRoundedRect(block.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);

        painter.setPen(text);
        const QString titleText = entry.start.isValid()
            ? QStringLiteral("%1  %2").arg(QLocale().toString(entry.start, QLocale::ShortFormat), entry.title)
            : entry.title;
        const QString label = entry.locked
            ? QCoreApplication::translate("WeekGridWidget", "%1 [locked]").arg(titleText)
            : titleText;
        const QRectF textRect = block.adjusted(5, 2, -5, -2);
        painter.drawText(textRect, Qt::AlignLeft | Qt::AlignTop,
                         QFontMetricsF(font()).elidedText(label, Qt::ElideRight, textRect.width()));
    }

    // Focus cell.
    if (hasFocus()) {
        const int day = std::clamp(static_cast<int>(m_startDate.daysTo(m_focusDate)), 0, m_dayCount - 1);
        const QRectF column(grid.left() + day * columnWidth, grid.top(), columnWidth, grid.height());
        const double y = yForMinutes(m_focusMinutes);
        const double slot = std::max(10.0, (30.0 / kMinutesPerDay) * grid.height());
        QRectF focus(column.left() + 1, y, column.width() - 2, slot);
        painter.setPen(QPen(accent, 1.5, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(focus.intersected(grid), 3, 3);
    }

    // Now indicator.
    if (m_now.date() >= m_startDate && m_now.date() < m_startDate.addDays(m_dayCount)) {
        const int day = m_startDate.daysTo(m_now.date());
        const int minutes = m_now.time().hour() * 60 + m_now.time().minute();
        const double y = yForMinutes(minutes);
        const QColor nowColor(196, 86, 66);
        painter.setPen(QPen(nowColor, 1.5));
        painter.drawLine(QPointF(grid.left() + day * columnWidth, y),
                         QPointF(grid.left() + (day + 1) * columnWidth, y));
        painter.setBrush(nowColor);
        painter.setPen(Qt::NoPen);
        painter.drawEllipse(QPointF(grid.left() + day * columnWidth, y), 3.0, 3.0);
        painter.setPen(nowColor);
        painter.drawText(QRectF(0, y - 7, kGutter - 8, 14),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QCoreApplication::translate("WeekGridWidget", "now"));
    }

    if (m_entries.isEmpty()) {
        const QString message = QCoreApplication::translate(
            "WeekGridWidget", "No scheduled entries in this period.");
        QRectF box = grid.adjusted(grid.width() * 0.2, grid.height() * 0.42,
                                  -grid.width() * 0.2, -grid.height() * 0.42);
        painter.setPen(Qt::NoPen);
        QColor background = base;
        background.setAlpha(220);
        painter.setBrush(background);
        painter.drawRoundedRect(box, 6, 6);
        painter.setPen(muted);
        painter.drawText(box, Qt::AlignCenter | Qt::TextWordWrap, message);
    }
}

void WeekGridWidget::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Left:
        moveFocus(-1, 0);
        break;
    case Qt::Key_Right:
        moveFocus(1, 0);
        break;
    case Qt::Key_Up:
        moveFocus(0, -30);
        break;
    case Qt::Key_Down:
        moveFocus(0, 30);
        break;
    case Qt::Key_PageUp:
        moveFocus(0, -120);
        break;
    case Qt::Key_PageDown:
        moveFocus(0, 120);
        break;
    case Qt::Key_Home:
        goToToday();
        break;
    case Qt::Key_T:
        goToToday();
        break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    event->accept();
}

void WeekGridWidget::mousePressEvent(QMouseEvent *event)
{
    const QPointF position = event->position();
    if (gridRect().contains(position)) {
        m_focusDate = m_startDate.addDays(dayAt(position.x()));
        m_focusMinutes = minutesAt(position.y());
        announceFocus();
        setFocus(Qt::MouseFocusReason);
        update();
    }
    if (event->button() == Qt::LeftButton) {
        for (auto it = m_entries.crbegin(); it != m_entries.crend(); ++it) {
            if (it->locked) {
                continue;
            }
            const std::optional<QRectF> block = entryRect(*it);
            if (!block || !block->contains(position)) {
                continue;
            }
            m_dragId = it->id;
            m_pressPosition = position;
            m_dragDate = it->date;
            m_dragStart = it->start;
            m_dragMinutes = it->durationMinutes;
            m_resizing = position.y() > block->bottom() - 6.0;
            m_dragging = false;
            break;
        }
    }
    QWidget::mousePressEvent(event);
}

void WeekGridWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragId.isEmpty() && (event->buttons() & Qt::LeftButton)) {
        const QPointF delta = event->position() - m_pressPosition;
        if (delta.x() * delta.x() + delta.y() * delta.y() > 16.0) {
            m_dragging = true;
            setCursor(m_resizing ? Qt::SizeVerCursor : Qt::ClosedHandCursor);
        }
    }
    QWidget::mouseMoveEvent(event);
}

void WeekGridWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_dragId.isEmpty() && m_dragging) {
        const QPointF position = event->position();
        if (m_resizing) {
            const int startMinutes = m_dragStart.hour() * 60 + m_dragStart.minute();
            const int minutes = std::max(5, minutesAt(position.y()) - startMinutes);
            emit entryResized(m_dragId, minutes);
        } else {
            const QDate date = m_startDate.addDays(dayAt(position.x()));
            const int minutes = minutesAt(position.y());
            emit entryMoved(m_dragId, date, QTime(minutes / 60, minutes % 60));
        }
    }
    m_dragId.clear();
    m_dragging = false;
    m_resizing = false;
    unsetCursor();
    QWidget::mouseReleaseEvent(event);
}

void WeekGridWidget::focusInEvent(QFocusEvent *event)
{
    QWidget::focusInEvent(event);
    update();
}

void WeekGridWidget::focusOutEvent(QFocusEvent *event)
{
    QWidget::focusOutEvent(event);
    update();
}

void WeekGridWidget::moveFocus(int dayDelta, int minuteDelta)
{
    const int day = std::clamp(static_cast<int>(m_startDate.daysTo(m_focusDate)) + dayDelta, 0, m_dayCount - 1);
    m_focusDate = m_startDate.addDays(day);
    m_focusMinutes = std::clamp(m_focusMinutes + minuteDelta, 0, kMinutesPerDay - 1);
    announceFocus();
    update();
}

void WeekGridWidget::announceFocus()
{
    emit focusedDateChanged(m_focusDate);
}

} // namespace equilorien::desktop
