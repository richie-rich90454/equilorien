#include "pages/ScenariosPage.h"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardItem>
#include <QVBoxLayout>

namespace equilorien::desktop {

ScenariosPage::ScenariosPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);

    layout->addWidget(new PageHeader(tr("Scenarios"),
                                     tr("Explore alternatives without touching the real plan."), this));
    layout->addWidget(new Banner(
        tr("Scenarios are isolated from the real plan. Applying one is an explicit, confirmed action."),
        Banner::Tone::Warning, this));

    auto *toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);
    m_create = new QPushButton(tr("Create"), this);
    m_create->setProperty("primary", true);
    m_duplicate = new QPushButton(tr("Duplicate"), this);
    m_rename = new QPushButton(tr("Rename"), this);
    m_compare = new QPushButton(tr("Compare"), this);
    m_apply = new QPushButton(tr("Apply"), this);
    m_discard = new QPushButton(tr("Discard"), this);
    for (QPushButton *button : {m_create, m_duplicate, m_rename, m_compare, m_apply, m_discard}) {
        toolbar->addWidget(button);
    }
    toolbar->addStretch(1);
    layout->addLayout(toolbar);

    auto *splitter = new QSplitter(Qt::Horizontal, this);

    auto *listCard = new SectionCard(tr("Scenarios"), splitter);
    m_list = new QListWidget(listCard);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_listEmpty = new EmptyState(tr("No scenarios"),
                                 tr("Open a workspace to create scenarios."), listCard);
    listCard->contentLayout()->addWidget(m_list, 1);
    listCard->contentLayout()->addWidget(m_listEmpty);
    splitter->addWidget(listCard);

    auto *right = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(12);

    auto *names = new QHBoxLayout;
    names->setSpacing(12);
    auto *baselineCard = new SectionCard(tr("Baseline plan"), right);
    m_baselineLabel = new QLabel(baselineCard);
    m_baselineLabel->setWordWrap(true);
    baselineCard->contentLayout()->addWidget(m_baselineLabel);
    auto *scenarioCard = new SectionCard(tr("Selected scenario"), right);
    m_scenarioLabel = new QLabel(scenarioCard);
    m_scenarioLabel->setWordWrap(true);
    scenarioCard->contentLayout()->addWidget(m_scenarioLabel);
    names->addWidget(baselineCard, 1);
    names->addWidget(scenarioCard, 1);
    rightLayout->addLayout(names);

    auto *comparisonCard = new SectionCard(tr("Side-by-side comparison"), right);
    m_comparison = new DataTable({tr("Metric"), tr("Baseline"), tr("Scenario")},
                                 tr("Select a scenario to compare."), comparisonCard);
    m_comparisonNote = new QLabel(comparisonCard);
    m_comparisonNote->setObjectName(QStringLiteral("pageSubtitle"));
    m_comparisonNote->setWordWrap(true);
    comparisonCard->contentLayout()->addWidget(m_comparison);
    comparisonCard->contentLayout()->addWidget(m_comparisonNote);
    rightLayout->addWidget(comparisonCard, 1);

    splitter->addWidget(right);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);

    connect(m_list, &QListWidget::currentRowChanged, this, [this](int) {
        updateActions();
        updateComparison();
    });
    connect(m_create, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr("Create scenario"), tr("Name"), QLineEdit::Normal, tr("New scenario"), &ok);
        if (!ok) {
            return;
        }
        if (const QString error = m_facade->createScenario(name); !error.isEmpty()) {
            m_comparisonNote->setText(error);
            return;
        }
        refresh();
    });
    connect(m_duplicate, &QPushButton::clicked, this, [this] {
        if (QListWidgetItem *item = m_list->currentItem()) {
            if (const QString error = m_facade->duplicateScenario(item->data(Qt::UserRole).toString());
                !error.isEmpty()) {
                m_comparisonNote->setText(error);
                return;
            }
            refresh();
        }
    });
    connect(m_rename, &QPushButton::clicked, this, [this] {
        QListWidgetItem *item = m_list->currentItem();
        if (item == nullptr) {
            return;
        }
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr("Rename scenario"), tr("Name"), QLineEdit::Normal, item->text(), &ok);
        if (!ok) {
            return;
        }
        if (const QString error = m_facade->renameScenario(item->data(Qt::UserRole).toString(), name);
            !error.isEmpty()) {
            m_comparisonNote->setText(error);
            return;
        }
        refresh();
    });
    connect(m_compare, &QPushButton::clicked, this, &ScenariosPage::updateComparison);
    connect(m_apply, &QPushButton::clicked, this, [this] {
        QListWidgetItem *item = m_list->currentItem();
        if (item == nullptr) {
            return;
        }
        const QString id = item->data(Qt::UserRole).toString();
        QList<ScenarioChangeView> changes;
        if (const QString error = m_facade->validateScenarioApply(id, &changes); !error.isEmpty()) {
            m_comparisonNote->setText(error);
            return;
        }
        const auto answer = QMessageBox::question(
            this,
            tr("Apply scenario"),
            tr("Apply %1 change(s) from \"%2\" to the real plan?").arg(changes.size()).arg(item->text()));
        if (answer != QMessageBox::Yes) {
            return;
        }
        if (const QString error = m_facade->applyScenario(id); !error.isEmpty()) {
            m_comparisonNote->setText(error);
            return;
        }
        refresh();
        m_comparisonNote->setText(tr("Scenario applied."));
    });
    connect(m_discard, &QPushButton::clicked, this, [this] {
        QListWidgetItem *item = m_list->currentItem();
        if (item == nullptr) {
            return;
        }
        const auto answer = QMessageBox::question(
            this, tr("Discard scenario"), tr("Discard \"%1\" and its changes?").arg(item->text()));
        if (answer != QMessageBox::Yes) {
            return;
        }
        if (const QString error = m_facade->discardScenario(item->data(Qt::UserRole).toString());
            !error.isEmpty()) {
            m_comparisonNote->setText(error);
            return;
        }
        refresh();
    });

    refresh();
}

void ScenariosPage::refresh()
{
    const QString selectedId = m_list->currentItem() != nullptr
        ? m_list->currentItem()->data(Qt::UserRole).toString()
        : QString();

    const QSignalBlocker blocker(m_list);
    m_list->clear();
    for (const ScenarioSummary &scenario : m_facade->scenarios()) {
        auto *item = new QListWidgetItem(scenario.name, m_list);
        item->setData(Qt::UserRole, scenario.id);
        item->setData(Qt::UserRole + 1, scenario.changeCount);
        item->setData(Qt::UserRole + 2, scenario.status);
        if (!scenario.status.isEmpty()) {
            item->setToolTip(tr("Status: %1").arg(scenario.status));
        }
        if (scenario.id == selectedId) {
            m_list->setCurrentItem(item);
        }
    }
    if (m_list->currentItem() == nullptr && m_list->count() > 0) {
        m_list->setCurrentRow(0);
    }

    const WorkspaceStatus status = m_facade->status();
    m_baselineLabel->setText(status.isOpen
        ? (status.name.isEmpty() ? tr("Open workspace") : status.name)
        : tr("No workspace open"));
    m_listEmpty->setDescription(status.isOpen
        ? tr("Create a scenario to explore an alternative plan.")
        : tr("Open a workspace to create scenarios."));
    const bool empty = m_list->count() == 0;
    m_list->setVisible(!empty);
    m_listEmpty->setVisible(empty);

    updateActions();
    updateComparison();
}

void ScenariosPage::updateActions()
{
    QListWidgetItem *item = m_list->currentItem();
    const bool hasSelection = item != nullptr;
    const bool hasChanges = hasSelection && item->data(Qt::UserRole + 1).toInt() > 0;
    const bool alreadyApplied = hasSelection && item->data(Qt::UserRole + 2).toString() == QLatin1String("applied");
    const bool canEdit = m_facade->canEdit();
    m_create->setEnabled(canEdit);
    m_duplicate->setEnabled(canEdit && hasSelection);
    m_rename->setEnabled(canEdit && hasSelection);
    m_compare->setEnabled(hasSelection);
    m_apply->setEnabled(canEdit && hasChanges && !alreadyApplied);
    m_discard->setEnabled(canEdit && hasSelection);

    const QString tooltip = canEdit
        ? QString()
        : tr("Requires an open workspace adapter.");
    for (QPushButton *button : {m_create, m_duplicate, m_rename, m_apply, m_discard}) {
        button->setToolTip(tooltip);
    }
    if (alreadyApplied) {
        m_apply->setToolTip(tr("This scenario was already applied."));
    } else {
        m_apply->setToolTip(hasChanges ? tooltip : tr("The selected scenario has no stored changes."));
    }
}

void ScenariosPage::updateComparison()
{
    QListWidgetItem *item = m_list->currentItem();
    m_comparison->clear();
    if (item == nullptr) {
        m_scenarioLabel->setText(tr("No scenario selected"));
        m_comparisonNote->setText(m_facade->status().isOpen
            ? tr("Select a scenario to compare it with the baseline plan.")
            : tr("Open a workspace to compare scenarios."));
        return;
    }

    m_scenarioLabel->setText(item->text());
    const QList<ScenarioChangeView> changes =
        m_facade->scenarioChanges(item->data(Qt::UserRole).toString());
    for (const ScenarioChangeView &change : changes) {
        const QString metric = tr("%1 %2: %3").arg(change.entityKind, change.entityId, change.field);
        QList<QStandardItem *> row;
        row << new QStandardItem(metric)
            << new QStandardItem(change.oldValue.isEmpty() ? tr("(none)") : change.oldValue)
            << new QStandardItem(change.newValue.isEmpty() ? tr("(none)") : change.newValue);
        for (QStandardItem *cell : row) {
            cell->setEditable(false);
        }
        m_comparison->model()->appendRow(row);
    }
    m_comparisonNote->setText(changes.isEmpty()
        ? tr("This scenario has no stored changes.")
        : tr("%1 change(s) compared with the baseline plan.").arg(changes.size()));
}

void ScenariosPage::notifyNotConnected(const QString &action)
{
    m_comparisonNote->setText(tr("%1 is not connected to a workspace adapter in this build.").arg(action));
}

} // namespace equilorien::desktop
