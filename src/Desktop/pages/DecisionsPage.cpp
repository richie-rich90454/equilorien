#include "pages/DecisionsPage.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMap>
#include <QStandardItem>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

#include "Decisions/OpportunityCost.h"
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
    m_alternatives = new DataTable({tr("Run and alternative"), tr("Score"), tr("Rank"), tr("Rationale")},
                                   tr("No alternatives yet."), alternativesCard);
    alternativesCard->contentLayout()->addWidget(m_alternatives);
    rightColumn->addWidget(alternativesCard);

    auto *opportunityCard = new SectionCard(tr("Opportunity cost"), this);
    opportunityCard->setSubtitle(tr("Computed by the Decisions opportunity-cost engine from scored alternatives. It is only as meaningful as the stored scores."));
    m_opportunity = new DataTable({tr("Alternative"), tr("Displaced plan"), tr("Opportunity cost")},
                                  tr("No scored alternatives to analyze."), opportunityCard);
    opportunityCard->contentLayout()->addWidget(m_opportunity);
    rightColumn->addWidget(opportunityCard);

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
    for (const DecisionAlternativeView &alternative : m_facade->decisionAlternatives()) {
        appendRow(m_alternatives,
                  {tr("%1: %2").arg(alternative.runId.left(8), alternative.label),
                   alternative.hasScore ? QString::number(alternative.score, 'f', 3) : notAvailable(),
                   alternative.hasRank ? QString::number(alternative.rank) : notAvailable(),
                   alternative.rationale.isEmpty() ? notAvailable() : alternative.rationale});
    }

    m_curve->clear();
    m_curve->setEmptyMessage(tr("No benefit model is stored in this workspace, so a marginal-benefit curve cannot be computed. The alternatives below are recorded scores, not marginal benefit."));
    updateOpportunityCost();
    updateNotes();
}

void DecisionsPage::updateOpportunityCost()
{
    m_opportunity->clear();
    std::vector<decisions::CandidatePlan> candidates;
    QMap<QString, DecisionAlternativeView> byId;
    for (const DecisionAlternativeView &alternative : m_facade->decisionAlternatives()) {
        if (!alternative.hasScore) {
            continue;
        }
        const QString key = alternative.runId + QLatin1Char(':') + alternative.optionId;
        decisions::CandidatePlan candidate;
        candidate.id = key.toStdString();
        candidate.value = alternative.score;
        candidate.availability = core::Availability::Known;
        candidates.push_back(std::move(candidate));
        byId.insert(key, alternative);
    }
    if (candidates.empty()) {
        return;
    }

    // The best feasible plan here is the single highest-scored alternative.
    // This is an exact best response over the supplied candidates, not a claim
    // that a full planner was run.
    const auto evaluator = [](const std::vector<decisions::CandidatePlan> &available)
        -> std::optional<decisions::PlanEvaluation> {
        if (available.empty()) {
            return std::nullopt;
        }
        const auto best = std::max_element(
            available.begin(), available.end(),
            [](const decisions::CandidatePlan &a, const decisions::CandidatePlan &b) {
                return a.value < b.value;
            });
        decisions::PlanEvaluation evaluation;
        evaluation.value = best->value;
        evaluation.selectedIds = {best->id};
        evaluation.status = core::SolverStatus::ProvenOptimal;
        evaluation.basis = "best single scored alternative";
        return evaluation;
    };

    const decisions::OpportunityCostReport report =
        decisions::computeOpportunityCosts(candidates, evaluator);
    for (const decisions::OpportunityCostEntry &entry : report.entries) {
        const DecisionAlternativeView alternative = byId.value(QString::fromStdString(entry.candidateId));
        appendRow(m_opportunity,
                  {alternative.label,
                   entry.displacedPlan ? QString::number(entry.displacedPlan->value, 'f', 3) : notAvailable(),
                   entry.opportunityCost ? QString::number(*entry.opportunityCost, 'f', 3) : notAvailable()});
    }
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
        m_missing->addItem(tr("No benefit model is stored, so marginal benefit cannot be estimated."));
        m_missing->addItem(tr("No cost estimates or preference weights are stored for these alternatives."));
        m_sensitivity->setText(responsibilities.isEmpty()
            ? tr("Add responsibilities before comparing decisions.")
            : tr("Sensitivity is limited to the recorded scores; no benefit model or preference weights are stored."));
    }
}

} // namespace equilorien::desktop
