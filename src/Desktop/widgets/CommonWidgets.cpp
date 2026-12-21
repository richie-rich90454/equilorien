#include "widgets/CommonWidgets.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStyle>
#include <QTableView>
#include <QVBoxLayout>

namespace equilorien::desktop {
namespace {

QString translated(const char *text)
{
    return QCoreApplication::translate("CommonWidgets", text);
}

void repolish(QWidget *widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

} // namespace

QString notAvailable()
{
    return translated("Not available");
}

QString formatDuration(int minutes)
{
    if (minutes < 0) {
        return notAvailable();
    }
    const int hours = minutes / 60;
    const int rest = minutes % 60;
    if (hours > 0 && rest > 0) {
        return translated("%1 h %2 min").arg(hours).arg(rest);
    }
    if (hours > 0) {
        return translated("%1 h").arg(hours);
    }
    return translated("%1 min").arg(rest);
}

QString formatPercent(double value, int decimals)
{
    return QLocale().toString(value, 'f', decimals) + QLatin1Char('%');
}

QString formatDate(const QDate &date)
{
    if (!date.isValid()) {
        return notAvailable();
    }
    return QLocale().toString(date, QLocale::LongFormat);
}

QString formatTime(const QTime &time)
{
    if (!time.isValid()) {
        return notAvailable();
    }
    return QLocale().toString(time, QLocale::ShortFormat);
}

// -- PageHeader -------------------------------------------------------------
PageHeader::PageHeader(const QString &title, const QString &subtitle, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);

    auto *textColumn = new QVBoxLayout;
    textColumn->setSpacing(2);

    auto *titleLabel = new QLabel(title, this);
    titleLabel->setObjectName(QStringLiteral("pageTitle"));
    titleLabel->setWordWrap(true);
    textColumn->addWidget(titleLabel);

    m_subtitle = new QLabel(subtitle, this);
    m_subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    m_subtitle->setWordWrap(true);
    m_subtitle->setVisible(!subtitle.isEmpty());
    textColumn->addWidget(m_subtitle);

    layout->addLayout(textColumn, 1);

    m_actions = new QHBoxLayout;
    m_actions->setSpacing(8);
    layout->addLayout(m_actions);
}

void PageHeader::setSubtitle(const QString &subtitle)
{
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

QHBoxLayout *PageHeader::actionsLayout() const
{
    return m_actions;
}

void PageHeader::addAction(QWidget *action)
{
    if (action != nullptr) {
        m_actions->addWidget(action);
    }
}

// -- EmptyState -------------------------------------------------------------
EmptyState::EmptyState(const QString &title, const QString &description, QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("emptyState"));
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(20, 20, 20, 20);
    m_layout->setSpacing(6);

    m_title = new QLabel(title, this);
    m_title->setObjectName(QStringLiteral("emptyTitle"));
    m_title->setAlignment(Qt::AlignCenter);
    m_title->setWordWrap(true);
    m_layout->addWidget(m_title);

    m_description = new QLabel(description, this);
    m_description->setObjectName(QStringLiteral("emptyDescription"));
    m_description->setAlignment(Qt::AlignCenter);
    m_description->setWordWrap(true);
    m_layout->addWidget(m_description);
}

void EmptyState::setTitle(const QString &title)
{
    m_title->setText(title);
}

void EmptyState::setDescription(const QString &description)
{
    m_description->setText(description);
}

void EmptyState::addAction(QWidget *action)
{
    if (action != nullptr) {
        m_layout->addSpacing(6);
        m_layout->addWidget(action, 0, Qt::AlignCenter);
    }
}

// -- MetricDisplay ----------------------------------------------------------
MetricDisplay::MetricDisplay(const QString &caption, QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("metric"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(3);

    m_caption = new QLabel(caption, this);
    m_caption->setObjectName(QStringLiteral("metricCaption"));
    layout->addWidget(m_caption);

    m_value = new QLabel(notAvailable(), this);
    m_value->setObjectName(QStringLiteral("metricValue"));
    m_value->setProperty("available", false);
    layout->addWidget(m_value);

    m_detail = new QLabel(this);
    m_detail->setObjectName(QStringLiteral("metricDetail"));
    m_detail->setWordWrap(true);
    m_detail->hide();
    layout->addWidget(m_detail);
}

void MetricDisplay::setValue(const QString &value, const QString &detail)
{
    m_value->setText(value);
    m_value->setProperty("available", true);
    repolish(m_value);
    m_detail->setText(detail);
    m_detail->setVisible(!detail.isEmpty());
}

void MetricDisplay::setUnavailable(const QString &detail)
{
    m_value->setText(notAvailable());
    m_value->setProperty("available", false);
    repolish(m_value);
    m_detail->setText(detail);
    m_detail->setVisible(!detail.isEmpty());
}

QString MetricDisplay::value() const
{
    return m_value->text();
}

// -- SectionCard ------------------------------------------------------------
SectionCard::SectionCard(const QString &title, QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("card"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 16);
    layout->setSpacing(8);

    m_title = new QLabel(title, this);
    m_title->setObjectName(QStringLiteral("cardTitle"));
    layout->addWidget(m_title);

    m_subtitle = new QLabel(this);
    m_subtitle->setObjectName(QStringLiteral("cardSubtitle"));
    m_subtitle->setWordWrap(true);
    m_subtitle->hide();
    layout->addWidget(m_subtitle);

    m_content = new QVBoxLayout;
    m_content->setSpacing(8);
    layout->addLayout(m_content, 1);
}

QVBoxLayout *SectionCard::contentLayout() const
{
    return m_content;
}

void SectionCard::setTitle(const QString &title)
{
    m_title->setText(title);
}

void SectionCard::setSubtitle(const QString &subtitle)
{
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

// -- Banner -----------------------------------------------------------------
Banner::Banner(const QString &text, Tone tone, QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("banner"));
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 9, 12, 9);
    layout->setSpacing(8);

    m_label = new QLabel(text, this);
    m_label->setObjectName(QStringLiteral("bannerText"));
    m_label->setWordWrap(true);
    layout->addWidget(m_label, 1);

    setTone(tone);
}

void Banner::setText(const QString &text)
{
    m_label->setText(text);
}

void Banner::setTone(Tone tone)
{
    const char *key = "info";
    if (tone == Tone::Warning) {
        key = "warning";
    } else if (tone == Tone::Neutral) {
        key = "neutral";
    }
    setProperty("tone", QString::fromLatin1(key));
    repolish(this);
}

// -- DataTable --------------------------------------------------------------
DataTable::DataTable(const QStringList &headers, const QString &emptyMessage, QWidget *parent)
    : QWidget(parent)
{
    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels(headers);

    // Sorting is proxy-based and only starts when the user clicks a header, so
    // rows keep their insertion order until then. Locale-aware comparison makes
    // German umlauts and Chinese text sort the way the chosen language expects.
    m_proxy = new QSortFilterProxyModel(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->setSortLocaleAware(true);
    m_proxy->setDynamicSortFilter(true);

    m_view = new QTableView(this);
    m_view->setModel(m_proxy);
    m_view->setMinimumHeight(170);
    m_view->setWordWrap(false);
    m_view->setShowGrid(false);
    m_view->setAlternatingRowColors(true);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->verticalHeader()->setVisible(false);
    m_view->horizontalHeader()->setStretchLastSection(true);
    m_view->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_view->horizontalHeader()->setHighlightSections(false);
    m_view->horizontalHeader()->setSortIndicatorShown(true);
    connect(m_view->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int section) {
        m_sortOrder = section == m_sortColumn && m_sortOrder == Qt::AscendingOrder
            ? Qt::DescendingOrder
            : Qt::AscendingOrder;
        m_sortColumn = section;
        m_view->horizontalHeader()->setSortIndicator(section, m_sortOrder);
        m_proxy->sort(section, m_sortOrder);
    });

    m_empty = new QLabel(emptyMessage, this);
    m_empty->setObjectName(QStringLiteral("tableEmpty"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(m_view);
    layout->addWidget(m_empty);

    connect(m_model, &QAbstractItemModel::rowsInserted, this, &DataTable::updateEmptyState);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, &DataTable::updateEmptyState);
    connect(m_model, &QAbstractItemModel::modelReset, this, &DataTable::updateEmptyState);

    updateEmptyState();
}

QStandardItemModel *DataTable::model() const
{
    return m_model;
}

QTableView *DataTable::view() const
{
    return m_view;
}

int DataTable::currentSourceRow() const
{
    const QModelIndex current = m_view->currentIndex();
    return current.isValid() ? m_proxy->mapToSource(current).row() : -1;
}

void DataTable::setEmptyMessage(const QString &message)
{
    m_empty->setText(message);
}

void DataTable::clear()
{
    m_model->removeRows(0, m_model->rowCount());
}

bool DataTable::isEmpty() const
{
    return m_model->rowCount() == 0;
}

void DataTable::updateEmptyState()
{
    m_empty->setVisible(m_model->rowCount() == 0);
}

// -- WorkspacePage ----------------------------------------------------------
WorkspacePage::WorkspacePage(WorkspaceFacade *facade, QWidget *parent)
    : QWidget(parent)
    , m_facade(facade)
{
}

WorkspaceFacade *WorkspacePage::facade() const
{
    return m_facade;
}

} // namespace equilorien::desktop
