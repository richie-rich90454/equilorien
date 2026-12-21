#pragma once

#include <QDate>
#include <QFrame>
#include <QString>
#include <QTime>
#include <QWidget>

#include "core/WorkspaceFacade.h"

class QHBoxLayout;
class QLabel;
class QSortFilterProxyModel;
class QStandardItemModel;
class QTableView;
class QVBoxLayout;

namespace equilorien::desktop {

// -- formatting -------------------------------------------------------------
// Shared presentation helpers. They never invent a value: unknown input is
// rendered as "Not available".
QString notAvailable();
QString formatDuration(int minutes);
QString formatPercent(double value, int decimals = 0);
QString formatDate(const QDate &date);
QString formatTime(const QTime &time);

// -- reusable widgets -------------------------------------------------------
class PageHeader : public QWidget {
    Q_OBJECT
public:
    explicit PageHeader(const QString &title, const QString &subtitle = QString(),
                        QWidget *parent = nullptr);

    void setSubtitle(const QString &subtitle);
    QHBoxLayout *actionsLayout() const;
    void addAction(QWidget *action);

private:
    QLabel *m_title = nullptr;
    QLabel *m_subtitle = nullptr;
    QHBoxLayout *m_actions = nullptr;
};

class EmptyState : public QFrame {
    Q_OBJECT
public:
    explicit EmptyState(const QString &title, const QString &description,
                        QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setDescription(const QString &description);
    void addAction(QWidget *action);

private:
    QLabel *m_title = nullptr;
    QLabel *m_description = nullptr;
    QVBoxLayout *m_layout = nullptr;
};

class MetricDisplay : public QFrame {
    Q_OBJECT
public:
    explicit MetricDisplay(const QString &caption, QWidget *parent = nullptr);

    void setValue(const QString &value, const QString &detail = QString());
    void setUnavailable(const QString &detail = QString());
    QString value() const;

private:
    QLabel *m_caption = nullptr;
    QLabel *m_value = nullptr;
    QLabel *m_detail = nullptr;
};

class SectionCard : public QFrame {
    Q_OBJECT
public:
    explicit SectionCard(const QString &title, QWidget *parent = nullptr);

    QVBoxLayout *contentLayout() const;
    void setTitle(const QString &title);
    void setSubtitle(const QString &subtitle);

private:
    QLabel *m_title = nullptr;
    QLabel *m_subtitle = nullptr;
    QVBoxLayout *m_content = nullptr;
};

class Banner : public QFrame {
    Q_OBJECT
public:
    enum class Tone { Info, Warning, Neutral };

    explicit Banner(const QString &text, Tone tone = Tone::Info, QWidget *parent = nullptr);

    void setText(const QString &text);
    void setTone(Tone tone);

private:
    QLabel *m_label = nullptr;
};

// A table with headers that stays visible when it has no rows, plus a muted
// empty-state message underneath. Pages fill model() when the facade has data.
class DataTable : public QWidget {
    Q_OBJECT
public:
    explicit DataTable(const QStringList &headers, const QString &emptyMessage,
                       QWidget *parent = nullptr);

    QStandardItemModel *model() const;
    QTableView *view() const;
    // Row in model(), even after the user sorted the view. Pages that map a
    // selected row back to facade data must use this, not currentIndex().row().
    int currentSourceRow() const;
    void setEmptyMessage(const QString &message);
    void clear();
    bool isEmpty() const;

private:
    void updateEmptyState();

    QStandardItemModel *m_model = nullptr;
    QSortFilterProxyModel *m_proxy = nullptr;
    QTableView *m_view = nullptr;
    QLabel *m_empty = nullptr;
    int m_sortColumn = -1;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};

// Common base for the nine workspaces. refresh() re-reads the facade; it must
// be safe to call at any time.
class WorkspacePage : public QWidget {
    Q_OBJECT
public:
    explicit WorkspacePage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    WorkspaceFacade *facade() const;
    virtual void refresh() = 0;

protected:
    WorkspaceFacade *m_facade = nullptr;
};

} // namespace equilorien::desktop
