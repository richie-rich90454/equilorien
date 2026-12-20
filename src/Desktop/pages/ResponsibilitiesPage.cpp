#include "pages/ResponsibilitiesPage.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateEdit>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QTableView>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>

namespace equilorien::desktop {
namespace {

enum Column { TitleColumn = 0, CategoryColumn, StatusColumn, DueColumn, UrgencyColumn, ImportanceColumn };
// The responsibility identity travels with the title cell.
constexpr int IdRole = Qt::UserRole + 1;

struct CaptureParse {
    QString title;
    QString category;
    QDate dueDate;
    QString priority;
    QStringList recognized;
};

CaptureParse parseCapture(const QString &text)
{
    CaptureParse result;
    QString working = text;

    const QRegularExpression dueExpression(
        QStringLiteral("(?:^|\\s)due:(\\d{4}-\\d{2}-\\d{2})(?=\\s|$)"));
    const auto dueMatch = dueExpression.match(working);
    if (dueMatch.hasMatch()) {
        const QDate date = QDate::fromString(dueMatch.captured(1), Qt::ISODate);
        if (date.isValid()) {
            result.dueDate = date;
            result.recognized << QCoreApplication::translate("ResponsibilitiesPage", "due %1")
                                    .arg(QLocale().toString(date, QLocale::ShortFormat));
            working.remove(dueMatch.capturedStart(), dueMatch.capturedLength());
        }
    }

    const QRegularExpression categoryExpression(
        QStringLiteral("(?:^|\\s)#([\\p{L}\\p{N}_-]+)"));
    const auto categoryMatch = categoryExpression.match(working);
    if (categoryMatch.hasMatch()) {
        result.category = categoryMatch.captured(1);
        result.recognized << QCoreApplication::translate("ResponsibilitiesPage", "category %1")
                                .arg(result.category);
        working.remove(categoryMatch.capturedStart(), categoryMatch.capturedLength());
    }

    const QRegularExpression priorityExpression(
        QStringLiteral("(?:^|\\s)!(high|medium|low)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    const auto priorityMatch = priorityExpression.match(working);
    if (priorityMatch.hasMatch()) {
        result.priority = priorityMatch.captured(1).toLower();
        result.recognized << QCoreApplication::translate("ResponsibilitiesPage", "priority %1")
                                .arg(result.priority);
        working.remove(priorityMatch.capturedStart(), priorityMatch.capturedLength());
    }

    result.title = working.simplified();
    return result;
}

class ResponsibilityFilterProxy final : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    void setCategory(const QString &category)
    {
        m_category = category;
        invalidateFilter();
    }

    void setStatus(const QString &status)
    {
        m_status = status;
        invalidateFilter();
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        if (!QSortFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent)) {
            return false;
        }
        const auto value = [&](int column) {
            return sourceModel()->index(sourceRow, column, sourceParent).data(Qt::UserRole).toString();
        };
        if (!m_category.isEmpty() && value(CategoryColumn).compare(m_category, Qt::CaseInsensitive) != 0) {
            return false;
        }
        if (!m_status.isEmpty() && value(StatusColumn).compare(m_status, Qt::CaseInsensitive) != 0) {
            return false;
        }
        return true;
    }

private:
    QString m_category;
    QString m_status;
};

QStringList knownStatuses()
{
    return {QCoreApplication::translate("ResponsibilitiesPage", "Not started"),
            QCoreApplication::translate("ResponsibilitiesPage", "In progress"),
            QCoreApplication::translate("ResponsibilitiesPage", "Blocked"),
            QCoreApplication::translate("ResponsibilitiesPage", "Done")};
}

} // namespace

ResponsibilitiesPage::ResponsibilitiesPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);

    auto *header = new PageHeader(tr("Responsibilities"),
                                 tr("Everything you are responsible for, in one place."), this);
    m_newButton = new QPushButton(tr("New responsibility"), header);
    m_newButton->setProperty("primary", true);
    m_bulkButton = new QPushButton(tr("Bulk edit"), header);
    m_bulkButton->setEnabled(false);
    header->addAction(m_newButton);
    header->addAction(m_bulkButton);
    layout->addWidget(header);

    auto *toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search responsibilities"));
    m_search->setClearButtonEnabled(true);
    m_categoryFilter = new QComboBox(this);
    m_categoryFilter->setAccessibleName(tr("Category filter"));
    m_statusFilter = new QComboBox(this);
    m_statusFilter->setAccessibleName(tr("Status filter"));
    m_sortMode = new QComboBox(this);
    m_sortMode->setAccessibleName(tr("Sort order"));
    m_sortMode->addItem(tr("Due date"));
    m_sortMode->addItem(tr("Title"));
    m_sortMode->addItem(tr("Category"));
    m_sortMode->addItem(tr("Importance"));
    m_viewMode = new QComboBox(this);
    m_viewMode->setAccessibleName(tr("View mode"));
    m_viewMode->addItem(tr("List"));
    m_viewMode->addItem(tr("Table"));
    m_viewMode->addItem(tr("Tree"));
    toolbar->addWidget(m_search, 1);
    toolbar->addWidget(m_categoryFilter);
    toolbar->addWidget(m_statusFilter);
    toolbar->addWidget(m_sortMode);
    toolbar->addWidget(m_viewMode);
    layout->addLayout(toolbar);

    auto *captureRow = new QHBoxLayout;
    captureRow->setSpacing(8);
    m_capture = new QLineEdit(this);
    m_capture->setPlaceholderText(tr("Quick capture: write a title, then #category due:2026-02-01 !high"));
    m_capture->setAccessibleName(tr("Quick capture"));
    m_captureButton = new QPushButton(tr("Capture"), this);
    m_captureButton->setEnabled(false);
    m_captureButton->setToolTip(tr("Capture requires an open workspace adapter."));
    captureRow->addWidget(m_capture, 1);
    captureRow->addWidget(m_captureButton);
    layout->addLayout(captureRow);
    m_captureFeedback = new QLabel(this);
    m_captureFeedback->setObjectName(QStringLiteral("pageSubtitle"));
    m_captureFeedback->setWordWrap(true);
    layout->addWidget(m_captureFeedback);

    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels({tr("Title"), tr("Category"), tr("Status"),
                                        tr("Due"), tr("Urgency"), tr("Importance")});
    m_proxy = new ResponsibilityFilterProxy(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_proxy->setFilterKeyColumn(-1);
    m_proxy->setSortRole(Qt::UserRole);
    m_proxy->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_proxy->sort(DueColumn, Qt::AscendingOrder);

    m_listView = new QListView(this);
    m_tableView = new QTableView(this);
    m_treeView = new QTreeView(this);
    for (QAbstractItemView *view : {static_cast<QAbstractItemView *>(m_listView),
                                   static_cast<QAbstractItemView *>(m_tableView),
                                   static_cast<QAbstractItemView *>(m_treeView)}) {
        view->setModel(m_proxy);
        view->setSelectionBehavior(QAbstractItemView::SelectRows);
        view->setSelectionMode(QAbstractItemView::ExtendedSelection);
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setAlternatingRowColors(true);
        connect(view->selectionModel(), &QItemSelectionModel::selectionChanged,
                this, &ResponsibilitiesPage::updateSelectionActions);
        connect(view, &QAbstractItemView::doubleClicked,
                this, [this](const QModelIndex &) { openEditor(); });
    }
    m_tableView->setSortingEnabled(true);
    m_treeView->setSortingEnabled(true);
    m_tableView->verticalHeader()->setVisible(false);
    m_treeView->setRootIsDecorated(false);
    m_treeView->setUniformRowHeights(true);
    m_treeView->header()->setStretchLastSection(true);
    m_tableView->horizontalHeader()->setStretchLastSection(true);

    m_views = new QStackedWidget(this);
    m_views->addWidget(m_listView);
    m_views->addWidget(m_tableView);
    m_views->addWidget(m_treeView);
    m_views->setMinimumHeight(240);
    layout->addWidget(m_views, 1);

    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setObjectName(QStringLiteral("tableEmpty"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    layout->addWidget(m_emptyLabel);

    connect(m_newButton, &QPushButton::clicked, this, &ResponsibilitiesPage::openEditor);
    connect(m_bulkButton, &QPushButton::clicked, this, &ResponsibilitiesPage::openBulkEdit);
    connect(m_captureButton, &QPushButton::clicked, this, &ResponsibilitiesPage::capture);
    connect(m_capture, &QLineEdit::textChanged, this, &ResponsibilitiesPage::updateCaptureFeedback);
    connect(m_capture, &QLineEdit::returnPressed, this, [this] {
        if (m_captureButton->isEnabled()) {
            capture();
        }
    });
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_proxy->setFilterFixedString(text);
    });
    connect(m_categoryFilter, &QComboBox::currentIndexChanged, this, [this](int) { applyFilters(); });
    connect(m_statusFilter, &QComboBox::currentIndexChanged, this, [this](int) { applyFilters(); });
    connect(m_sortMode, &QComboBox::currentIndexChanged, this, [this](int) { applySort(); });
    connect(m_viewMode, &QComboBox::currentIndexChanged, this, [this](int index) { applyViewMode(index); });
    connect(m_proxy, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex &, int, int) { updateEmptyLabel(); });
    connect(m_proxy, &QAbstractItemModel::rowsRemoved, this, [this](const QModelIndex &, int, int) { updateEmptyLabel(); });
    connect(m_proxy, &QAbstractItemModel::modelReset, this, &ResponsibilitiesPage::updateEmptyLabel);
    connect(m_proxy, &QAbstractItemModel::layoutChanged, this, [this] { updateEmptyLabel(); });

    updateCaptureFeedback();
    refresh();
}

void ResponsibilitiesPage::refresh()
{
    m_model->removeRows(0, m_model->rowCount());
    for (const ResponsibilitySummary &item : m_facade->responsibilities()) {
        auto *title = new QStandardItem(item.title);
        title->setData(item.title, Qt::UserRole);
        title->setData(item.id, IdRole);
        auto *category = new QStandardItem(item.category.isEmpty() ? tr("Uncategorized") : item.category);
        category->setData(item.category, Qt::UserRole);
        auto *status = new QStandardItem(item.status.isEmpty() ? tr("Not started") : item.status);
        status->setData(item.status, Qt::UserRole);
        auto *due = new QStandardItem(item.dueDate.isValid() ? formatDate(item.dueDate) : notAvailable());
        due->setData(item.dueDate, Qt::UserRole);
        auto *urgency = new QStandardItem(item.urgency > 0.0 ? QString::number(item.urgency, 'f', 0) : notAvailable());
        urgency->setData(item.urgency, Qt::UserRole);
        auto *importance = new QStandardItem(item.importance > 0.0 ? QString::number(item.importance, 'f', 0) : notAvailable());
        importance->setData(item.importance, Qt::UserRole);
        for (QStandardItem *cell : {title, category, status, due, urgency, importance}) {
            cell->setEditable(false);
        }
        m_model->appendRow({title, category, status, due, urgency, importance});
    }

    rebuildFilters();
    applyFilters();
    updateEmptyLabel();
    updateSelectionActions();

    m_captureButton->setToolTip(m_facade->canEdit()
        ? tr("Capture the parsed responsibility.")
        : tr("Capture requires an open workspace adapter."));
}

void ResponsibilitiesPage::selectResponsibility(const QString &id)
{
    if (id.isEmpty()) {
        return;
    }
    {
        const QSignalBlocker blocker(m_search);
        m_search->clear();
        m_proxy->setFilterFixedString(QString());
    }
    {
        const QSignalBlocker categoryBlocker(m_categoryFilter);
        const QSignalBlocker statusBlocker(m_statusFilter);
        m_categoryFilter->setCurrentIndex(0);
        m_statusFilter->setCurrentIndex(0);
    }
    applyFilters();

    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QStandardItem *item = m_model->item(row, TitleColumn);
        if (item == nullptr || item->data(IdRole).toString() != id) {
            continue;
        }
        const QModelIndex proxyIndex = m_proxy->mapFromSource(m_model->index(row, TitleColumn));
        if (!proxyIndex.isValid()) {
            return;
        }
        for (QAbstractItemView *view : {static_cast<QAbstractItemView *>(m_listView),
                                       static_cast<QAbstractItemView *>(m_tableView),
                                       static_cast<QAbstractItemView *>(m_treeView)}) {
            view->setCurrentIndex(proxyIndex);
            view->scrollTo(proxyIndex);
        }
        return;
    }
}

void ResponsibilitiesPage::rebuildFilters()
{
    const QString selectedCategory = m_categoryFilter->currentData().toString();
    const QString selectedStatus = m_statusFilter->currentData().toString();

    QSet<QString> categories;
    QSet<QString> statuses;
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QString category = m_model->index(row, CategoryColumn).data(Qt::UserRole).toString();
        const QString status = m_model->index(row, StatusColumn).data(Qt::UserRole).toString();
        if (!category.isEmpty()) {
            categories.insert(category);
        }
        if (!status.isEmpty()) {
            statuses.insert(status);
        }
    }

    const QSignalBlocker categoryBlocker(m_categoryFilter);
    const QSignalBlocker statusBlocker(m_statusFilter);

    m_categoryFilter->clear();
    m_categoryFilter->addItem(tr("All categories"), QString());
    QStringList sortedCategories = categories.values();
    sortedCategories.sort(Qt::CaseInsensitive);
    for (const QString &category : sortedCategories) {
        m_categoryFilter->addItem(category, category);
    }
    m_categoryFilter->setCurrentIndex(std::max(0, m_categoryFilter->findData(selectedCategory)));

    m_statusFilter->clear();
    m_statusFilter->addItem(tr("All statuses"), QString());
    QStringList sortedStatuses = statuses.values();
    sortedStatuses.sort(Qt::CaseInsensitive);
    for (const QString &status : sortedStatuses) {
        m_statusFilter->addItem(status, status);
    }
    m_statusFilter->setCurrentIndex(std::max(0, m_statusFilter->findData(selectedStatus)));
}

void ResponsibilitiesPage::applyFilters()
{
    auto *proxy = static_cast<ResponsibilityFilterProxy *>(m_proxy);
    proxy->setCategory(m_categoryFilter->currentData().toString());
    proxy->setStatus(m_statusFilter->currentData().toString());
}

void ResponsibilitiesPage::applySort()
{
    switch (m_sortMode->currentIndex()) {
    case 0:
        m_proxy->sort(DueColumn, Qt::AscendingOrder);
        break;
    case 1:
        m_proxy->sort(TitleColumn, Qt::AscendingOrder);
        break;
    case 2:
        m_proxy->sort(CategoryColumn, Qt::AscendingOrder);
        break;
    default:
        m_proxy->sort(ImportanceColumn, Qt::DescendingOrder);
        break;
    }
}

void ResponsibilitiesPage::applyViewMode(int index)
{
    m_views->setCurrentIndex(index);
    updateSelectionActions();
}

void ResponsibilitiesPage::updateSelectionActions()
{
    QAbstractItemView *view = nullptr;
    switch (m_views->currentIndex()) {
    case 0:
        view = m_listView;
        break;
    case 1:
        view = m_tableView;
        break;
    default:
        view = m_treeView;
        break;
    }
    const int count = view->selectionModel() != nullptr
        ? static_cast<int>(view->selectionModel()->selectedRows().size())
        : 0;
    m_bulkButton->setEnabled(count > 0);
    m_bulkButton->setText(count > 0 ? tr("Bulk edit (%1)").arg(count) : tr("Bulk edit"));
}

void ResponsibilitiesPage::updateEmptyLabel()
{
    const bool empty = m_proxy->rowCount() == 0;
    m_emptyLabel->setVisible(empty);
    if (!empty) {
        return;
    }
    if (!m_facade->status().isOpen) {
        m_emptyLabel->setText(tr("No workspace is open. Responsibilities appear here when one is."));
    } else if (m_model->rowCount() > 0) {
        m_emptyLabel->setText(tr("No responsibilities match the current filter."));
    } else {
        m_emptyLabel->setText(tr("No responsibilities yet. Use quick capture or the editor to add one."));
    }
}

void ResponsibilitiesPage::updateCaptureFeedback()
{
    const QString text = m_capture->text();
    const CaptureParse parsed = parseCapture(text);
    if (text.trimmed().isEmpty()) {
        m_captureFeedback->setText(tr("Recognized fields appear here as you type. Try #academics due:2026-02-01 !high."));
        m_captureButton->setEnabled(false);
        return;
    }

    QString feedback;
    if (parsed.recognized.isEmpty()) {
        feedback = tr("No structured fields recognized. The whole text is kept as the title.");
    } else {
        feedback = tr("Recognized: %1.").arg(parsed.recognized.join(QStringLiteral(", ")));
    }
    if (parsed.title.isEmpty()) {
        feedback += QLatin1Char(' ') + tr("Add a title.");
    } else {
        feedback += QLatin1Char(' ') + tr("Title: %1").arg(parsed.title);
    }
    if (parsed.priority.isEmpty()) {
        feedback += QLatin1Char(' ') + tr("Priority is not part of the saved fields yet.");
    }
    m_captureFeedback->setText(feedback);
    m_captureButton->setEnabled(m_facade->canEdit() && !parsed.title.isEmpty());
}

void ResponsibilitiesPage::capture()
{
    if (!m_facade->canEdit()) {
        return;
    }
    const CaptureParse parsed = parseCapture(m_capture->text());
    if (parsed.title.isEmpty()) {
        return;
    }
    const QString error = m_facade->createResponsibility(
        parsed.title, parsed.category, QString(), parsed.dueDate, QString());
    if (!error.isEmpty()) {
        m_captureFeedback->setText(error);
        return;
    }
    m_capture->clear();
    refresh();
    m_captureFeedback->setText(tr("Responsibility added."));
}

void ResponsibilitiesPage::openEditor()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Responsibility editor"));
    dialog.setMinimumWidth(520);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setSpacing(10);

    if (!m_facade->canEdit()) {
        layout->addWidget(new Banner(tr("No workspace is open. You can review the editor, but saving is unavailable."),
                                    Banner::Tone::Info, &dialog));
    }

    auto addSection = [&dialog, layout](const QString &title, bool expanded, QWidget *body) {
        auto *toggle = new QToolButton(&dialog);
        toggle->setText(title);
        toggle->setCheckable(true);
        toggle->setChecked(expanded);
        toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        toggle->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        body->setVisible(expanded);
        QObject::connect(toggle, &QToolButton::toggled, body, [toggle, body](bool on) {
            body->setVisible(on);
            toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        });
        layout->addWidget(toggle);
        layout->addWidget(body);
    };

    auto *essential = new QWidget(&dialog);
    auto *essentialForm = new QFormLayout(essential);
    auto *title = new QLineEdit(essential);
    title->setPlaceholderText(tr("What needs to be done?"));
    auto *category = new QComboBox(essential);
    category->setEditable(true);
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QString value = m_model->index(row, CategoryColumn).data(Qt::UserRole).toString();
        if (!value.isEmpty() && category->findText(value) < 0) {
            category->addItem(value);
        }
    }
    auto *status = new QComboBox(essential);
    status->addItems(knownStatuses());
    auto *dueRow = new QWidget(essential);
    auto *dueLayout = new QHBoxLayout(dueRow);
    dueLayout->setContentsMargins(0, 0, 0, 0);
    auto *hasDue = new QCheckBox(tr("Has due date"), dueRow);
    auto *due = new QDateEdit(QDate::currentDate(), dueRow);
    due->setCalendarPopup(true);
    due->setEnabled(false);
    QObject::connect(hasDue, &QCheckBox::toggled, due, &QDateEdit::setEnabled);
    dueLayout->addWidget(hasDue);
    dueLayout->addWidget(due, 1);
    essentialForm->addRow(tr("Title"), title);
    essentialForm->addRow(tr("Category"), category);
    essentialForm->addRow(tr("Status"), status);
    essentialForm->addRow(tr("Due"), dueRow);
    addSection(tr("Essential"), true, essential);

    auto *recommended = new QWidget(&dialog);
    auto *recommendedForm = new QFormLayout(recommended);
    auto *importance = new QSlider(Qt::Horizontal, recommended);
    importance->setRange(0, 100);
    auto *importanceValue = new QLabel(QStringLiteral("0"), recommended);
    auto *importanceRow = new QWidget(recommended);
    auto *importanceLayout = new QHBoxLayout(importanceRow);
    importanceLayout->setContentsMargins(0, 0, 0, 0);
    importanceLayout->addWidget(importance, 1);
    importanceLayout->addWidget(importanceValue);
    QObject::connect(importance, &QSlider::valueChanged, importanceValue,
                     [importanceValue](int value) { importanceValue->setText(QString::number(value)); });
    auto *urgency = new QSlider(Qt::Horizontal, recommended);
    urgency->setRange(0, 100);
    auto *urgencyValue = new QLabel(QStringLiteral("0"), recommended);
    auto *urgencyRow = new QWidget(recommended);
    auto *urgencyLayout = new QHBoxLayout(urgencyRow);
    urgencyLayout->setContentsMargins(0, 0, 0, 0);
    urgencyLayout->addWidget(urgency, 1);
    urgencyLayout->addWidget(urgencyValue);
    QObject::connect(urgency, &QSlider::valueChanged, urgencyValue,
                     [urgencyValue](int value) { urgencyValue->setText(QString::number(value)); });
    auto *estimate = new QSpinBox(recommended);
    estimate->setRange(0, 24 * 60);
    estimate->setSingleStep(15);
    estimate->setSpecialValueText(tr("Not estimated"));
    estimate->setSuffix(tr(" min"));
    auto *notes = new QPlainTextEdit(recommended);
    notes->setPlaceholderText(tr("Context, constraints, or anything you do not want to forget."));
    notes->setMinimumHeight(70);
    recommendedForm->addRow(tr("Importance"), importanceRow);
    recommendedForm->addRow(tr("Urgency"), urgencyRow);
    recommendedForm->addRow(tr("Estimated effort"), estimate);
    recommendedForm->addRow(tr("Notes"), notes);
    addSection(tr("Recommended"), true, recommended);

    auto *advanced = new QWidget(&dialog);
    auto *advancedForm = new QFormLayout(advanced);
    auto *tags = new QLineEdit(advanced);
    tags->setPlaceholderText(tr("Comma-separated tags"));
    auto *recurrence = new QComboBox(advanced);
    recurrence->addItems({tr("None"), tr("Daily"), tr("Weekly"), tr("Monthly")});
    auto *priority = new QComboBox(advanced);
    priority->addItems({tr("Use urgency and importance"), tr("Low"), tr("Medium"), tr("High")});
    advancedForm->addRow(tr("Tags"), tags);
    advancedForm->addRow(tr("Recurrence"), recurrence);
    advancedForm->addRow(tr("Priority override"), priority);
    addSection(tr("Advanced"), false, advanced);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *cancel = new QPushButton(tr("Cancel"), &dialog);
    auto *save = new QPushButton(tr("Save"), &dialog);
    save->setProperty("primary", true);
    save->setEnabled(m_facade->canEdit() && !title->text().trimmed().isEmpty());
    QObject::connect(title, &QLineEdit::textChanged, save, [save, title, this](const QString &text) {
        save->setEnabled(m_facade->canEdit() && !text.trimmed().isEmpty());
    });
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(save, &QPushButton::clicked, &dialog, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    if (dialog.exec() == QDialog::Accepted) {
        // Hidden sections keep their values, so everything the user entered is
        // passed on even when a section is collapsed.
        const QDate dueDate = hasDue->isChecked() ? due->date() : QDate();
        const QString error = m_facade->createResponsibility(
            title->text(),
            category->currentText(),
            status->currentText(),
            dueDate,
            notes->toPlainText(),
            importance->value(),
            urgency->value(),
            estimate->value());
        if (!error.isEmpty()) {
            m_captureFeedback->setText(error);
        } else {
            refresh();
            m_captureFeedback->setText(tr("Responsibility added."));
        }
    }
}

void ResponsibilitiesPage::openBulkEdit()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Bulk edit responsibilities"));
    auto *layout = new QVBoxLayout(&dialog);

    QAbstractItemView *view = m_views->currentIndex() == 0 ? static_cast<QAbstractItemView *>(m_listView)
        : (m_views->currentIndex() == 1 ? static_cast<QAbstractItemView *>(m_tableView)
                                       : static_cast<QAbstractItemView *>(m_treeView));
    const int count = view->selectionModel() != nullptr
        ? static_cast<int>(view->selectionModel()->selectedRows().size())
        : 0;
    layout->addWidget(new QLabel(tr("%1 selected.").arg(count), &dialog));

    auto *form = new QFormLayout;
    auto *status = new QComboBox(&dialog);
    status->addItem(tr("Leave unchanged"), QString());
    for (const QString &value : knownStatuses()) {
        status->addItem(value, value);
    }
    auto *category = new QComboBox(&dialog);
    category->setEditable(true);
    category->addItem(tr("Leave unchanged"), QString());
    form->addRow(tr("Status"), status);
    form->addRow(tr("Category"), category);
    layout->addLayout(form);

    if (!m_facade->canEdit()) {
        layout->addWidget(new Banner(tr("Applying changes requires an open workspace adapter."),
                                    Banner::Tone::Info, &dialog));
    }

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *cancel = new QPushButton(tr("Cancel"), &dialog);
    auto *apply = new QPushButton(tr("Apply"), &dialog);
    apply->setProperty("primary", true);
    apply->setEnabled(m_facade->canEdit() && count > 0);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(apply);
    layout->addLayout(buttons);

    if (dialog.exec() == QDialog::Accepted) {
        const QString newStatus = status->currentData().toString();
        const QString newCategory = category->currentIndex() == 0 ? QString() : category->currentText().trimmed();
        const QModelIndexList rows = view->selectionModel() != nullptr
            ? view->selectionModel()->selectedRows()
            : QModelIndexList();
        int failures = 0;
        QString firstError;
        for (const QModelIndex &row : rows) {
            const QString id = m_proxy->index(row.row(), TitleColumn).data(IdRole).toString();
            if (id.isEmpty()) {
                continue;
            }
            const QString error = m_facade->updateResponsibility(id, newStatus, newCategory);
            if (!error.isEmpty()) {
                ++failures;
                if (firstError.isEmpty()) {
                    firstError = error;
                }
            }
        }
        refresh();
        if (failures == 0) {
            m_captureFeedback->setText(tr("Updated %1 responsibilities.").arg(rows.size()));
        } else {
            m_captureFeedback->setText(
                tr("%1 of %2 updates failed: %3").arg(failures).arg(rows.size()).arg(firstError));
        }
    }
}

} // namespace equilorien::desktop
