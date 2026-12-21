#include "pages/ScenariosPage.h"

#include <QHBoxLayout>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QSpinBox>
#include <QStandardItem>
#include <QVBoxLayout>

#include <functional>
#include <vector>

namespace equilorien::desktop {

namespace {

// A typed editor for one scenario field: numeric and date fields get real
// widgets instead of being edited as free text.
QString promptTypedValue(QWidget *parent, const QString &title, const QString &kind,
                         const QString &initial, bool *ok)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    QWidget *editor = nullptr;
    std::function<QString()> read;
    if (kind == QLatin1String("integer")) {
        auto *widget = new QSpinBox(&dialog);
        widget->setRange(-1000000000, 1000000000);
        widget->setValue(initial.toInt());
        editor = widget;
        read = [widget] { return QString::number(widget->value()); };
    } else if (kind == QLatin1String("decimal")) {
        auto *widget = new QDoubleSpinBox(&dialog);
        widget->setDecimals(2);
        widget->setRange(-1000000000.0, 1000000000.0);
        widget->setValue(initial.toDouble());
        editor = widget;
        read = [widget] { return QString::number(widget->value()); };
    } else if (kind == QLatin1String("date")) {
        auto *widget = new QDateEdit(&dialog);
        widget->setCalendarPopup(true);
        const QDate date = QDate::fromString(initial, Qt::ISODate);
        widget->setDate(date.isValid() ? date : QDate::currentDate());
        editor = widget;
        read = [widget] { return widget->date().toString(Qt::ISODate); };
    } else {
        auto *widget = new QLineEdit(&dialog);
        widget->setText(initial);
        editor = widget;
        read = [widget] { return widget->text(); };
    }
    layout->addWidget(editor);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        *ok = false;
        return {};
    }
    *ok = true;
    return read();
}

} // namespace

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
    m_addChange = new QPushButton(tr("Add change..."), this);
    m_guided = new QPushButton(tr("Guided scenario..."), this);
    m_edit = new QPushButton(tr("Edit change..."), this);
    m_reset = new QPushButton(tr("Reset"), this);
    m_export = new QPushButton(tr("Export report..."), this);
    m_compare = new QPushButton(tr("Compare"), this);
    m_apply = new QPushButton(tr("Apply"), this);
    m_discard = new QPushButton(tr("Discard"), this);
    for (QPushButton *button : {m_create, m_duplicate, m_rename, m_addChange, m_guided, m_edit, m_reset, m_export,
                                m_compare, m_apply, m_discard}) {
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
    m_compareWith = new QComboBox(comparisonCard);
    m_compareWith->setAccessibleName(tr("Compare selected scenario with"));
    m_compareWith->addItem(tr("Baseline plan"), QString());
    comparisonCard->contentLayout()->addWidget(m_compareWith);
    m_comparison = new DataTable({tr("Dimension"), tr("Selected"), tr("Compared with")},
                                 tr("Select a scenario to compare."), comparisonCard);
    m_comparisonNote = new QLabel(comparisonCard);
    m_comparisonNote->setObjectName(QStringLiteral("pageSubtitle"));
    m_comparisonNote->setWordWrap(true);
    comparisonCard->contentLayout()->addWidget(m_comparison);
    comparisonCard->contentLayout()->addWidget(m_comparisonNote);
    m_showEffectsButton = new QPushButton(tr("Show consequences"), comparisonCard);
    comparisonCard->contentLayout()->addWidget(m_showEffectsButton);
    m_effects = new DataTable({tr("Kind"), tr("Entity"), tr("Field"), tr("Old"), tr("New"), tr("Explanation")},
                              tr("No classified consequences yet."), comparisonCard);
    comparisonCard->contentLayout()->addWidget(m_effects);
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
    connect(m_edit, &QPushButton::clicked, this, &ScenariosPage::editSelectedChange);
    connect(m_addChange, &QPushButton::clicked, this, &ScenariosPage::addSelectedChange);
    connect(m_guided, &QPushButton::clicked, this, &ScenariosPage::addGuidedScenario);
    connect(m_showEffectsButton, &QPushButton::clicked, this, &ScenariosPage::showEffects);
    connect(m_reset, &QPushButton::clicked, this, &ScenariosPage::resetSelected);
    connect(m_export, &QPushButton::clicked, this, &ScenariosPage::exportSelected);
    connect(m_compare, &QPushButton::clicked, this, &ScenariosPage::updateComparison);
    connect(m_compareWith, &QComboBox::currentIndexChanged, this, [this](int) { updateComparison(); });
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
    const QList<ScenarioSummary> stored = m_facade->scenarios();
    for (const ScenarioSummary &scenario : stored) {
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

    const QString compareId = m_compareWith->currentData().toString();
    {
        const QSignalBlocker compareBlocker(m_compareWith);
        m_compareWith->clear();
        m_compareWith->addItem(tr("Baseline plan"), QString());
        const QString currentId = m_list->currentItem() != nullptr
            ? m_list->currentItem()->data(Qt::UserRole).toString()
            : QString();
        for (const ScenarioSummary &scenario : stored) {
            if (scenario.id == currentId) {
                continue;
            }
            m_compareWith->addItem(scenario.name, scenario.id);
        }
        const int index = m_compareWith->findData(compareId);
        m_compareWith->setCurrentIndex(index >= 0 ? index : 0);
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
    m_addChange->setEnabled(canEdit && hasSelection);
    m_guided->setEnabled(canEdit && hasSelection);
    m_edit->setEnabled(canEdit && hasChanges);
    m_reset->setEnabled(canEdit && hasChanges);
    m_export->setEnabled(hasSelection);
    m_compare->setEnabled(hasSelection);
    m_showEffectsButton->setEnabled(hasSelection);
    m_apply->setEnabled(canEdit && hasChanges && !alreadyApplied);
    m_discard->setEnabled(canEdit && hasSelection);

    const QString tooltip = canEdit
        ? QString()
        : tr("Requires an open workspace adapter.");
    for (QPushButton *button : {m_create, m_duplicate, m_rename, m_addChange, m_edit, m_reset, m_apply, m_discard}) {
        button->setToolTip(tooltip);
    }
    m_addChange->setToolTip(hasSelection
        ? tr("Record a change from the current workspace state.")
        : tr("Select a scenario first."));
    m_edit->setToolTip(hasChanges ? tr("Change the new value of a stored change.")
                                 : tr("The selected scenario has no stored changes."));
    m_reset->setToolTip(hasChanges ? tr("Remove every stored change and return to the baseline.")
                                  : tr("The selected scenario has no stored changes."));
    m_export->setToolTip(hasSelection ? tr("Write a readable report of this scenario.")
                                     : tr("Select a scenario first."));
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

    const QString selectedId = item->data(Qt::UserRole).toString();
    m_scenarioLabel->setText(item->text());
    const QList<ScenarioChangeView> selectedChanges = m_facade->scenarioChanges(selectedId);

    auto appendRow = [this](const QString &dimension, const QString &left, const QString &right) {
        QList<QStandardItem *> row;
        row << new QStandardItem(dimension)
            << new QStandardItem(left.isEmpty() ? tr("(none)") : left)
            << new QStandardItem(right.isEmpty() ? tr("(none)") : right);
        for (QStandardItem *cell : row) {
            cell->setEditable(false);
        }
        m_comparison->model()->appendRow(row);
    };

    const QString compareId = m_compareWith->currentData().toString();
    // Outcome dimensions computed from the effective values, never a raw field
    // dump: each row says whether it is direct, propagated, inferred or
    // unavailable.
    const auto appendOutcomeRows = [this, &appendRow, &selectedId, &compareId] {
        const ScenarioComparisonView outcome = m_facade->compareScenarios(selectedId, compareId);
        for (const ScenarioComparisonRowView &row : outcome.rows) {
            appendRow(tr("%1 [%2]").arg(row.dimension, row.kind), row.left, row.right);
        }
        return outcome;
    };

    if (compareId.isEmpty()) {
        for (const ScenarioChangeView &change : selectedChanges) {
            const QString dimension = tr("%1 %2: %3").arg(change.entityKind, change.entityId, change.field);
            appendRow(dimension, change.oldValue, change.newValue);
        }
        const ScenarioComparisonView outcome = appendOutcomeRows();
        m_comparisonNote->setText(selectedChanges.isEmpty()
            ? (outcome.rows.isEmpty()
                   ? tr("This scenario has no stored changes.")
                   : tr("%1 outcome dimension(s) compared with the baseline plan.").arg(outcome.rows.size()))
            : tr("%1 change(s) and %2 outcome dimension(s) compared with the baseline plan.")
                  .arg(selectedChanges.size())
                  .arg(outcome.rows.size()));
        return;
    }

    const QList<ScenarioChangeView> otherChanges = m_facade->scenarioChanges(compareId);
    auto keyOf = [](const ScenarioChangeView &change) {
        return change.entityKind + QLatin1Char('\x1f') + change.entityId + QLatin1Char('\x1f')
            + change.field;
    };
    QMap<QString, ScenarioChangeView> selectedByKey;
    QMap<QString, ScenarioChangeView> otherByKey;
    for (const ScenarioChangeView &change : selectedChanges) {
        selectedByKey.insert(keyOf(change), change);
    }
    for (const ScenarioChangeView &change : otherChanges) {
        otherByKey.insert(keyOf(change), change);
    }
    QMap<QString, ScenarioChangeView> all = selectedByKey;
    for (auto it = otherByKey.constBegin(); it != otherByKey.constEnd(); ++it) {
        all.insert(it.key(), it.value());
    }

    int differing = 0;
    for (const ScenarioChangeView &change : all) {
        const QString key = keyOf(change);
        const ScenarioChangeView *selected = selectedByKey.contains(key) ? &selectedByKey[key] : nullptr;
        const ScenarioChangeView *other = otherByKey.contains(key) ? &otherByKey[key] : nullptr;
        // A change absent from a scenario means that scenario still has the
        // baseline value recorded as the other scenario's old value.
        const QString baseline = selected != nullptr ? selected->oldValue
                                                     : (other != nullptr ? other->oldValue : QString());
        const QString selectedValue = selected != nullptr ? selected->newValue : baseline;
        const QString otherValue = other != nullptr ? other->newValue : baseline;
        if (selectedValue == otherValue) {
            continue;
        }
        ++differing;
        appendRow(tr("%1 %2: %3").arg(change.entityKind, change.entityId, change.field),
                  selectedValue, otherValue);
    }
    const ScenarioComparisonView outcome = appendOutcomeRows();
    m_comparisonNote->setText(differing == 0 && outcome.rows.isEmpty()
        ? tr("The two scenarios do not differ on any stored dimension.")
        : tr("%1 field difference(s) and %2 outcome dimension(s) differ between the two scenarios.")
              .arg(differing)
              .arg(outcome.rows.size()));
}

void ScenariosPage::addSelectedChange()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item == nullptr) {
        return;
    }
    const QString scenarioId = item->data(Qt::UserRole).toString();

    bool ok = false;
    const QStringList kinds{tr("Responsibility"), tr("Course"), tr("Assessment")};
    const QString kindLabel =
        QInputDialog::getItem(this, tr("Add change"), tr("Entity kind"), kinds, 0, false, &ok);
    if (!ok) {
        return;
    }

    QString kind;
    QStringList entityLabels;
    QStringList entityIds;
    if (kindLabel == kinds[0]) {
        kind = QStringLiteral("responsibility");
        for (const ResponsibilitySummary &summary : m_facade->responsibilities()) {
            entityLabels << tr("%1 (%2)").arg(summary.title, summary.id.left(8));
            entityIds << summary.id;
        }
    } else if (kindLabel == kinds[1]) {
        kind = QStringLiteral("course");
        for (const CourseSummary &summary : m_facade->courses()) {
            entityLabels << tr("%1 %2 (%3)").arg(summary.code, summary.title, summary.id.left(8));
            entityIds << summary.id;
        }
    } else {
        kind = QStringLiteral("assessment");
        for (const AssessmentSummary &summary : m_facade->assessments()) {
            entityLabels << tr("%1 - %2 (%3)").arg(summary.courseCode, summary.title, summary.id.left(8));
            entityIds << summary.id;
        }
    }
    if (entityLabels.isEmpty()) {
        m_comparisonNote->setText(tr("There is no %1 to change in this workspace.").arg(kind));
        return;
    }
    const QString entityLabel =
        QInputDialog::getItem(this, tr("Add change"), tr("Entity"), entityLabels, 0, false, &ok);
    if (!ok) {
        return;
    }
    const QString entityId = entityIds.value(entityLabels.indexOf(entityLabel));

    const QList<ScenarioFieldView> definitions = m_facade->scenarioFields();
    QStringList fieldLabels;
    QMap<QString, ScenarioFieldView> definitionByLabel;
    for (const ScenarioFieldView &definition : definitions) {
        if (definition.entityKind == kind) {
            fieldLabels << definition.label;
            definitionByLabel.insert(definition.label, definition);
        }
    }
    if (fieldLabels.isEmpty()) {
        m_comparisonNote->setText(tr("No changeable field is defined for %1.").arg(kind));
        return;
    }
    const QString fieldLabel =
        QInputDialog::getItem(this, tr("Add change"), tr("Field"), fieldLabels, 0, false, &ok);
    if (!ok) {
        return;
    }
    const ScenarioFieldView definition = definitionByLabel.value(fieldLabel);
    const QString field = definition.field;

    QString value;
    if (!definition.choices.isEmpty()) {
        value = QInputDialog::getItem(this, tr("Add change"), tr("New value"), definition.choices, 0, true, &ok);
    } else {
        value = promptTypedValue(this, tr("Add change"), definition.kind, QString(), &ok);
    }
    if (!ok) {
        return;
    }

    const QString error =
        m_facade->addScenarioChange(scenarioId, kind, entityId, field, value);
    m_comparisonNote->setText(error.isEmpty() ? tr("Change added.") : error);
    refresh();
}

void ScenariosPage::editSelectedChange()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item == nullptr) {
        return;
    }
    const QString id = item->data(Qt::UserRole).toString();
    const QList<ScenarioChangeView> changes = m_facade->scenarioChanges(id);
    if (changes.isEmpty()) {
        return;
    }
    QStringList choices;
    for (int index = 0; index < changes.size(); ++index) {
        const ScenarioChangeView &change = changes[index];
        choices << tr("%1. %2 %3: %4 -> %5")
                       .arg(index + 1)
                       .arg(change.entityKind, change.entityId, change.field,
                            change.oldValue, change.newValue);
    }
    bool ok = false;
    const QString choice = QInputDialog::getItem(
        this, tr("Edit change"), tr("Change"), choices, 0, false, &ok);
    if (!ok) {
        return;
    }
    const int index = choices.indexOf(choice);
    if (index < 0) {
        return;
    }
    const ScenarioChangeView &change = changes[index];
    QString kind = QStringLiteral("text");
    for (const ScenarioFieldView &field : m_facade->scenarioFields()) {
        if (field.entityKind == change.entityKind && field.field == change.field) {
            kind = field.kind;
            break;
        }
    }
    const QString value = promptTypedValue(this, tr("Edit change"), kind, change.newValue, &ok);
    if (!ok) {
        return;
    }
    const QString error = m_facade->updateScenarioChange(id, index, value);
    m_comparisonNote->setText(error.isEmpty() ? tr("Change updated.") : error);
    refresh();
}

void ScenariosPage::addGuidedScenario()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item == nullptr) {
        return;
    }
    const QString scenarioId = item->data(Qt::UserRole).toString();
    const QList<ScenarioTemplateView> templates = m_facade->scenarioTemplates();
    if (templates.isEmpty()) {
        m_comparisonNote->setText(tr("No guided scenario templates are available in this build."));
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Guided scenario"));
    dialog.setMinimumWidth(480);
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *templateChoice = new QComboBox(&dialog);
    for (const ScenarioTemplateView &scenarioTemplate : templates) {
        templateChoice->addItem(scenarioTemplate.name, scenarioTemplate.id);
    }
    auto *entityChoice = new QComboBox(&dialog);
    form->addRow(tr("Template"), templateChoice);
    form->addRow(tr("Entity"), entityChoice);
    layout->addLayout(form);
    auto *description = new QLabel(&dialog);
    description->setWordWrap(true);
    description->setObjectName(QStringLiteral("pageSubtitle"));
    layout->addWidget(description);
    auto *fieldBody = new QWidget(&dialog);
    auto *fieldForm = new QFormLayout(fieldBody);
    layout->addWidget(fieldBody);

    struct TypedEditor {
        QString kind;
        std::function<QString()> read;
    };
    std::vector<TypedEditor> editors;
    QList<ScenarioTemplateView> ordered = templates;
    QList<QPair<QString, QString>> entities;

    auto rebuildEntities = [&] {
        entityChoice->clear();
        const int index = templateChoice->currentIndex();
        if (index < 0 || index >= ordered.size()) {
            return;
        }
        const ScenarioTemplateView &scenarioTemplate = ordered[index];
        description->setText(scenarioTemplate.description);
        entities.clear();
        const QString kind = scenarioTemplate.entityKind;
        if (kind == QLatin1String("responsibility")) {
            for (const ResponsibilitySummary &summary : m_facade->responsibilities()) {
                entities.append({tr("%1 (%2)").arg(summary.title, summary.id.left(8)), summary.id});
            }
        } else if (kind == QLatin1String("course")) {
            for (const CourseSummary &summary : m_facade->courses()) {
                entities.append({summary.code.isEmpty() ? summary.title : summary.code, summary.id});
            }
        } else if (kind == QLatin1String("assessment")) {
            for (const AssessmentSummary &summary : m_facade->assessments()) {
                entities.append({summary.title, summary.id});
            }
        }
        for (const auto &entity : entities) {
            entityChoice->addItem(entity.first, entity.second);
        }
    };

    auto rebuildFields = [&] {
        while (QLayoutItem *row = fieldForm->takeAt(0)) {
            if (QWidget *widget = row->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete row;
        }
        editors.clear();
        const int index = templateChoice->currentIndex();
        if (index < 0 || index >= ordered.size()) {
            return;
        }
        const ScenarioTemplateView &scenarioTemplate = ordered[index];
        for (int fieldIndex = 0; fieldIndex < scenarioTemplate.fieldLabels.size(); ++fieldIndex) {
            const QString kind = scenarioTemplate.fieldKinds.value(fieldIndex);
            const QString initial = scenarioTemplate.fieldDefaults.value(fieldIndex);
            QWidget *editor = nullptr;
            std::function<QString()> read;
            if (kind == QLatin1String("integer")) {
                auto *widget = new QSpinBox(fieldBody);
                widget->setRange(-1000000000, 1000000000);
                widget->setValue(initial.toInt());
                editor = widget;
                read = [widget] { return QString::number(widget->value()); };
            } else if (kind == QLatin1String("decimal")) {
                auto *widget = new QDoubleSpinBox(fieldBody);
                widget->setDecimals(2);
                widget->setRange(-1000000000.0, 1000000000.0);
                widget->setValue(initial.toDouble());
                editor = widget;
                read = [widget] { return QString::number(widget->value()); };
            } else if (kind == QLatin1String("date")) {
                auto *widget = new QDateEdit(fieldBody);
                widget->setCalendarPopup(true);
                const QDate date = QDate::fromString(initial, Qt::ISODate);
                widget->setDate(date.isValid() ? date : QDate::currentDate());
                editor = widget;
                read = [widget] { return widget->date().toString(Qt::ISODate); };
            } else if (kind == QLatin1String("boolean")) {
                auto *widget = new QComboBox(fieldBody);
                widget->addItem(tr("Yes"), QStringLiteral("true"));
                widget->addItem(tr("No"), QStringLiteral("false"));
                widget->setCurrentIndex(initial == QLatin1String("true") ? 0 : 1);
                editor = widget;
                read = [widget] { return widget->currentData().toString(); };
            } else {
                auto *widget = new QLineEdit(fieldBody);
                widget->setText(initial);
                editor = widget;
                read = [widget] { return widget->text(); };
            }
            fieldForm->addRow(scenarioTemplate.fieldLabels[fieldIndex], editor);
            editors.push_back(TypedEditor{kind, read});
        }
    };

    connect(templateChoice, &QComboBox::currentIndexChanged, &dialog, [&](int) {
        rebuildEntities();
        rebuildFields();
    });
    rebuildEntities();
    rebuildFields();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (entityChoice->currentData().toString().isEmpty()) {
        m_comparisonNote->setText(tr("There is no entity of the required kind in this workspace."));
        return;
    }
    QStringList values;
    for (const TypedEditor &editor : editors) {
        values << editor.read();
    }
    const QString error = m_facade->addScenarioTemplateChange(
        scenarioId, templateChoice->currentData().toString(), entityChoice->currentData().toString(), values);
    m_comparisonNote->setText(error.isEmpty() ? tr("Guided change added.") : error);
    refresh();
}

void ScenariosPage::showEffects()
{
    QListWidgetItem *item = m_list->currentItem();
    m_effects->clear();
    if (item == nullptr) {
        return;
    }
    const QList<ScenarioEffectView> effects =
        m_facade->scenarioEffects(item->data(Qt::UserRole).toString());
    for (const ScenarioEffectView &effect : effects) {
        QList<QStandardItem *> row;
        row << new QStandardItem(effect.kind)
            << new QStandardItem(effect.entityKind + QLatin1Char(' ') + effect.entityId.left(8))
            << new QStandardItem(effect.field)
            << new QStandardItem(effect.oldValue)
            << new QStandardItem(effect.newValue)
            << new QStandardItem(effect.explanation);
        for (QStandardItem *cell : row) {
            cell->setEditable(false);
        }
        m_effects->model()->appendRow(row);
    }
    m_comparisonNote->setText(effects.isEmpty()
        ? tr("This scenario has no classified consequences.")
        : tr("%1 consequence(s): direct changes, propagated consequences, inferred effects and unavailable "
             "information are listed separately by kind.").arg(effects.size()));
}

void ScenariosPage::resetSelected()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item == nullptr) {
        return;
    }
    if (QMessageBox::question(
            this, tr("Reset scenario"),
            tr("Remove every stored change from \"%1\" and return to the baseline?").arg(item->text()))
        != QMessageBox::Yes) {
        return;
    }
    const QString error = m_facade->resetScenario(item->data(Qt::UserRole).toString());
    m_comparisonNote->setText(error.isEmpty() ? tr("Scenario reset to the baseline.") : error);
    refresh();
}

void ScenariosPage::exportSelected()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item == nullptr) {
        return;
    }
    const QString suggestion = item->text().simplified().replace(QLatin1Char(' '), QLatin1Char('-'))
        + QStringLiteral("-report.txt");
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export scenario report"), suggestion, tr("Text files (*.txt);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    const QString error = m_facade->exportScenarioReport(item->data(Qt::UserRole).toString(), path);
    m_comparisonNote->setText(error.isEmpty() ? tr("Report written to %1.").arg(path) : error);
}

void ScenariosPage::notifyNotConnected(const QString &action)
{
    m_comparisonNote->setText(tr("%1 is not connected to a workspace adapter in this build.").arg(action));
}

} // namespace equilorien::desktop
