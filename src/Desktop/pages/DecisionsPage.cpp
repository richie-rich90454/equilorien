#include "pages/DecisionsPage.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QStandardItem>
#include <QVBoxLayout>

#include "widgets/CurveChart.h"

namespace equilorien::desktop {
namespace {

void appendRow(DataTable *table, const QStringList &values)
{
    QList<QStandardItem *> row;
    for (const QString &value : values) {
        auto *item = new QStandardItem(value);
        item->setEditable(false);
        row << item;
    }
    table->model()->appendRow(row);
}

QLabel *note(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageSubtitle"));
    label->setWordWrap(true);
    return label;
}

} // namespace

DecisionsPage::DecisionsPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    layout->addWidget(new PageHeader(tr("Decisions"),
                                     tr("Compare responsibilities and see what each extra unit of effort buys."), this));
    layout->addWidget(new Banner(
        tr("Factual values come from recorded data. Curves, sensitivity and confidence are model-based estimates and say so."),
        Banner::Tone::Info, this));

    auto *comparisonCard = new SectionCard(tr("Comparison"), this);
    m_comparison = new DataTable({tr("Responsibility"), tr("Urgency"), tr("Importance"), tr("Due"), tr("Basis")},
                                 tr("No responsibilities to compare. Open a workspace to load them."), comparisonCard);
    comparisonCard->contentLayout()->addWidget(m_comparison);
    layout->addWidget(comparisonCard, 1);

    auto *lower = new QHBoxLayout;
    lower->setSpacing(12);

    auto *curveCard = new SectionCard(tr("Marginal benefit"), this);
    curveCard->setSubtitle(tr("Model-based estimate. The benefit of the next unit of effort on each responsibility."));
    m_curve = new CurveChart(curveCard);
    m_curve->setAxisTitles(tr("Effort"), tr("Marginal benefit"));
    m_curve->setSeriesLabel(tr("Model-based estimate"));
    m_curve->setEmptyMessage(tr("No marginal-benefit data. It appears when alternatives and effort estimates exist."));
    curveCard->contentLayout()->addWidget(m_curve);
    lower->addWidget(curveCard, 2);

    auto *rightColumn = new QVBoxLayout;
    rightColumn->setSpacing(12);

    auto *alternativesCard = new SectionCard(tr("Alternatives"), this);
    m_alternatives = new DataTable({tr("Alternative"), tr("Expected benefit"), tr("Cost"), tr("Confidence")},
                                   tr("No alternatives yet."), alternativesCard);
    alternativesCard->contentLayout()->addWidget(m_alternatives);
    rightColumn->addWidget(alternativesCard);

    auto *sensitivityCard = new SectionCard(tr("Sensitivity notes"), this);
    m_sensitivity = note(tr("Open a workspace to analyze sensitivity."), sensitivityCard);
    sensitivityCard->contentLayout()->addWidget(m_sensitivity);
    rightColumn->addWidget(sensitivityCard);

    auto *missingCard = new SectionCard(tr("Missing information"), this);
    m_missing = new QListWidget(missingCard);
    m_missing->setSelectionMode(QAbstractItemView::NoSelection);
    m_missing->setFocusPolicy(Qt::NoFocus);
    m_missing->setMaximumHeight(120);
    missingCard->contentLayout()->addWidget(m_missing);
    rightColumn->addWidget(missingCard);

    lower->addLayout(rightColumn, 1);
    layout->addLayout(lower, 1);

    refresh();
}

void DecisionsPage::refresh()
{
    m_comparison->clear();
    for (const ResponsibilitySummary &item : m_facade->responsibilities()) {
        appendRow(m_comparison, {item.title,
                                 item.urgency > 0.0 ? QString::number(item.urgency, 'f', 0) : notAvailable(),
                                 item.importance > 0.0 ? QString::number(item.importance, 'f', 0) : notAvailable(),
                                 item.dueDate.isValid() ? formatDate(item.dueDate) : notAvailable(),
                                 tr("Recorded")});
    }

    m_alternatives->clear();
    m_curve->clear();
    updateNotes();
}

void DecisionsPage::updateNotes()
{
    const WorkspaceStatus status = m_facade->status();
    const QList<ResponsibilitySummary> responsibilities = m_facade->responsibilities();
    const QList<DecisionSummary> decisions = m_facade->decisions();

    m_missing->clear();
    if (!status.isOpen) {
        m_missing->addItem(tr("No workspace is open."));
        m_sensitivity->setText(tr("Open a workspace to analyze sensitivity."));
    } else {
        if (responsibilities.isEmpty()) {
            m_missing->addItem(tr("No responsibilities to compare."));
        }
        if (decisions.isEmpty()) {
            m_missing->addItem(tr("No saved decision alternatives."));
        }
        m_missing->addItem(tr("Cost estimates and preferences are required before a marginal-benefit curve can be computed."));
        m_sensitivity->setText(responsibilities.isEmpty()
            ? tr("Add responsibilities before comparing decisions.")
            : tr("No sensitivity analysis has been produced yet. It needs alternatives, cost estimates and preferences."));
    }
}

} // namespace equilorien::desktop
