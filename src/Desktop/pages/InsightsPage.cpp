#include "pages/InsightsPage.h"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPushButton>
#include <QStandardItem>
#include <QTableView>
#include <QVBoxLayout>

#include "widgets/CurveChart.h"

namespace equilorien::desktop {

InsightsPage::InsightsPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    layout->addWidget(new PageHeader(tr("Insights"),
                                     tr("How accurate your estimates are, and what the model would change."), this));
    layout->addWidget(new Banner(
        tr("Duration accuracy is calculated from recorded sessions. Calibration proposals and the workload chart are model-based estimates."),
        Banner::Tone::Info, this));

    auto *metrics = new QHBoxLayout;
    metrics->setSpacing(10);
    m_durationAccuracy = new MetricDisplay(tr("Duration accuracy"), this);
    m_calibration = new MetricDisplay(tr("Calibration"), this);
    m_workload = new MetricDisplay(tr("Workload"), this);
    metrics->addWidget(m_durationAccuracy);
    metrics->addWidget(m_calibration);
    metrics->addWidget(m_workload);
    layout->addLayout(metrics);

    auto *proposalCard = new SectionCard(tr("Calibration proposals"), this);
    proposalCard->setSubtitle(tr("Accepting a proposal changes future estimates. Recorded history is never rewritten."));
    m_proposals = new DataTable({tr("Proposal"), tr("Detail"), tr("Kind"), tr("State")},
                                 tr("No calibration proposals."), proposalCard);
    m_proposals->view()->setMinimumHeight(150);
    proposalCard->contentLayout()->addWidget(m_proposals);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    m_accept = new QPushButton(tr("Accept"), proposalCard);
    m_reject = new QPushButton(tr("Reject"), proposalCard);
    m_modify = new QPushButton(tr("Modify"), proposalCard);
    m_reset = new QPushButton(tr("Reset"), proposalCard);
    for (QPushButton *button : {m_accept, m_reject, m_modify, m_reset}) {
        button->setEnabled(false);
        actions->addWidget(button);
    }
    actions->addStretch(1);
    proposalCard->contentLayout()->addLayout(actions);
    m_actionNote = new QLabel(proposalCard);
    m_actionNote->setObjectName(QStringLiteral("pageSubtitle"));
    m_actionNote->setWordWrap(true);
    proposalCard->contentLayout()->addWidget(m_actionNote);
    layout->addWidget(proposalCard);

    auto *workloadCard = new SectionCard(tr("Workload"), this);
    workloadCard->setSubtitle(tr("Estimated effort per day across the visible plan."));
    m_workloadChart = new CurveChart(workloadCard);
    m_workloadChart->setStyle(CurveChart::Style::Bars);
    m_workloadChart->setAxisTitles(tr("Day"), tr("Estimated minutes"));
    m_workloadChart->setSeriesLabel(tr("Model-based estimate"));
    m_workloadChart->setEmptyMessage(tr("No workload data. It appears when the plan has estimated durations."));
    workloadCard->contentLayout()->addWidget(m_workloadChart);
    layout->addWidget(workloadCard, 1);

    connect(m_proposals->view()->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &InsightsPage::updateActions);
    auto runCalibrationAction = [this](QString (WorkspaceFacade::*action)(const QString &)) {
        const auto rows = m_proposals->view()->selectionModel()->selectedRows();
        if (rows.isEmpty()) {
            return;
        }
        const QString id = m_proposals->model()->item(rows.front().row(), 0)->data(Qt::UserRole).toString();
        const QString error = (m_facade->*action)(id);
        refresh();
        m_actionNote->setText(error.isEmpty() ? tr("Proposal updated.") : error);
    };
    connect(m_accept, &QPushButton::clicked, this,
            [runCalibrationAction] { runCalibrationAction(&WorkspaceFacade::acceptCalibration); });
    connect(m_reject, &QPushButton::clicked, this,
            [runCalibrationAction] { runCalibrationAction(&WorkspaceFacade::rejectCalibration); });
    connect(m_reset, &QPushButton::clicked, this,
            [runCalibrationAction] { runCalibrationAction(&WorkspaceFacade::resetCalibration); });
    connect(m_modify, &QPushButton::clicked, this, [this] {
        const auto rows = m_proposals->view()->selectionModel()->selectedRows();
        if (rows.isEmpty()) {
            return;
        }
        const QString id = m_proposals->model()->item(rows.front().row(), 0)->data(Qt::UserRole).toString();
        bool ok = false;
        const double multiplier = QInputDialog::getDouble(
            this, tr("Modify calibration"), tr("Multiplier"), 1.0, 0.01, 10.0, 2, &ok);
        if (!ok) {
            return;
        }
        const QString error = m_facade->modifyCalibration(id, multiplier);
        refresh();
        m_actionNote->setText(error.isEmpty() ? tr("Proposal updated.") : error);
    });

    refresh();
}

void InsightsPage::refresh()
{
    m_proposals->clear();
    for (const InsightSummary &insight : m_facade->insights()) {
        auto *title = new QStandardItem(insight.title);
        title->setData(insight.id, Qt::UserRole);
        title->setData(insight.state, Qt::UserRole + 1);
        QList<QStandardItem *> row;
        row << title
            << new QStandardItem(insight.detail)
            << new QStandardItem(insight.kind.isEmpty() ? tr("Unspecified") : insight.kind)
            << new QStandardItem(insight.state.isEmpty() ? tr("Unknown") : insight.state);
        for (QStandardItem *item : row) {
            item->setEditable(false);
        }
        m_proposals->model()->appendRow(row);
    }

    m_durationAccuracy->setUnavailable(tr("Needs recorded sessions."));
    m_calibration->setUnavailable(tr("Needs recorded sessions and estimates."));
    m_workload->setUnavailable(tr("Needs a plan with estimated durations."));
    m_workloadChart->clear();
    m_actionNote->clear();
    updateActions();
}

void InsightsPage::updateActions()
{
    const auto rows = m_proposals->view()->selectionModel()->selectedRows();
    const bool hasSelection = !rows.isEmpty();
    QString state;
    if (hasSelection) {
        state = m_proposals->model()->item(rows.front().row(), 0)->data(Qt::UserRole + 1).toString();
    }
    const bool openProposal = state == QLatin1String("submitted") || state == QLatin1String("modified")
        || state == QLatin1String("proposed");
    const bool decided = state == QLatin1String("accepted") || state == QLatin1String("rejected")
        || state == QLatin1String("modified");
    const bool canEdit = m_facade->canEdit();

    m_accept->setEnabled(hasSelection && canEdit && openProposal);
    m_reject->setEnabled(hasSelection && canEdit && openProposal);
    m_modify->setEnabled(hasSelection && canEdit && openProposal);
    m_reset->setEnabled(hasSelection && canEdit && decided);

    const QString unavailable = tr("Requires a selected proposal and an open workspace adapter.");
    m_accept->setToolTip(m_accept->isEnabled() ? QString() : unavailable);
    m_reject->setToolTip(m_reject->isEnabled() ? QString() : unavailable);
    m_modify->setToolTip(m_modify->isEnabled() ? QString() : unavailable);
    m_reset->setToolTip(m_reset->isEnabled() ? QString() : unavailable);
}

} // namespace equilorien::desktop
